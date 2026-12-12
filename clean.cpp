#define NOMINMAX
#include <windows.h>
#include <io.h>
#include <fcntl.h>
#include <share.h>
#include <sys/stat.h>
#include <memory>
#include <vector>
#include <algorithm>
#include <string_view>
#include <unordered_set>
#include "clean.hpp"
#include "miniz/miniz.h"
#include "pugixml/pugixml.hpp"

namespace clean {
namespace {
using namespace std;
void require(bool ok, const wchar_t* reason) { if (!ok) throw reason; }

string lower(string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
    return s;
}

struct Zip {
    mz_zip_archive z{};
    Zip() = default;
    Zip(const Zip&) = delete;
    ~Zip() { mz_zip_end(&z); }
    void read(FILE* f) {
        require(_fseeki64(f, 0, SEEK_SET) == 0 && mz_zip_reader_init_cfile(&z, f, 0, 0),
                L"无法读取，请检查格式或加密状态");
    }
    unsigned size() { return mz_zip_reader_get_num_files(&z); }
    mz_zip_archive_file_stat stat(unsigned i) {
        mz_zip_archive_file_stat info{};
        require(mz_zip_reader_file_stat(&z, i, &info) &&
                mz_zip_reader_get_filename(&z, i, nullptr, 0) == strlen(info.m_filename)+1,
                L"文档内的文件名异常或过长");
        return info;
    }
    string xml(unsigned i) {
        auto info = stat(i);
        require(info.m_uncomp_size && info.m_uncomp_size <= 16*1024*1024, L"属性文件为空或超过 16 MB");
        string s(size_t(info.m_uncomp_size), '\0');
        require(mz_zip_reader_extract_to_mem(&z,i,s.data(),s.size(),0), L"属性文件校验失败");
        return s;
    }
};

string_view local(pugi::xml_node node) {
    string_view s(node.name());
    return s.substr(s.rfind(':')+1);
}
bool customNS(pugi::xml_node node) {
    string name(node.name());
    auto i = name.find(':');
    string key = i==string::npos ? "xmlns" : "xmlns:"+name.substr(0,i);
    for (; node; node=node.parent()) {
        if (auto attr = node.attribute(key.c_str())) {
            string_view ns(attr.value());
            return ns=="http://schemas.openxmlformats.org/officeDocument/2006/custom-properties" ||
                   ns=="http://purl.oclc.org/ooxml/officeDocument/customProperties" ||
                   ns=="http://purl.oclc.org/ooxml/officeDocument/custom-properties";
        }
    }
    return false;
}

// Locate just one already-parsed XML element. Retain original entity spelling,
// namespace declarations, whitespace and every byte outside the selected spans.
size_t endOfElement(string_view xml, size_t pos) {
    int depth=0;
    while ((pos=xml.find('<',pos)) != string_view::npos) {
        auto tail=xml.substr(pos);
        string_view delimiter;
        if (tail.starts_with("<!--")) delimiter="-->";
        else if (tail.starts_with("<![CDATA[")) delimiter="]]>";
        else if (tail.starts_with("<?")) delimiter="?>";
        if (!delimiter.empty()) {
            auto end=xml.find(delimiter,pos+2);
            if (end==string_view::npos) break;
            pos=end+delimiter.size();
            continue;
        }
        bool closing=tail.starts_with("</");
        char quote=0;
        for (++pos; pos<xml.size(); ++pos) {
            char c=xml[pos];
            if (quote) { if (c==quote) quote=0; }
            else if (c=='\'' || c=='"') quote=c;
            else if (c=='>') break;
        }
        if (pos>=xml.size()) break;
        if (closing) --depth;
        else if (xml[pos-1]!='/') ++depth;
        ++pos;
        if (depth==0) return pos;
    }
    throw L"无法确认属性边界";
}

int strip(string& xml) {
    pugi::xml_document doc;
    auto parsed = doc.load_buffer(xml.data(),xml.size(),pugi::parse_full | pugi::parse_ws_pcdata);
    require(parsed && parsed.encoding==pugi::encoding_utf8 && xml.find('\0')==string::npos,
            L"自定义属性损坏或不是 UTF-8");
    auto root=doc.document_element();
    require(local(root)=="Properties" && customNS(root),L"自定义属性结构异常");
    for (auto n:doc.children())
        require(n.type()!=pugi::node_doctype && (n.type()!=pugi::node_element || n==root),
                L"自定义属性结构异常");
    vector<pair<size_t,size_t>> spans;
    for (auto n:root.children()) {
        if (n.type()!=pugi::node_element || local(n)!="property" || !customNS(n) ||
            lower(n.attribute("name").value())!="aigc") continue;
        auto off=n.offset_debug();
        require(off>0 && size_t(off)<xml.size() && xml[off-1]=='<',L"无法定位属性");
        size_t start=size_t(off)-1, end=endOfElement(xml,start);
        require(spans.empty() || start>=spans.back().second,L"自定义属性重叠");
        spans.emplace_back(start,end);
    }
    if (!spans.empty()) {
        string out;
        out.reserve(xml.size());
        size_t p=0;
        for (auto [a,b]:spans) { out.append(xml,p,a-p); p=b; }
        out.append(xml,p);
        xml.swap(out);
    }
    return int(spans.size());
}

using File=unique_ptr<FILE,decltype(&fclose)>;
struct Temporary {
    fs::path path;
    File file{nullptr, fclose};
    explicit Temporary(const fs::path& dir) {
        GUID guid{};
        wchar_t name[48]{};
        require(SUCCEEDED(CoCreateGuid(&guid)) && StringFromGUID2(guid,name,48),L"无法创建临时文件");
        path=dir/(wstring(name)+L".tmp");
        int fd=-1;
        require(!_wsopen_s(&fd,path.c_str(),_O_CREAT|_O_EXCL|_O_BINARY|_O_RDWR,
                           _SH_DENYRW,_S_IREAD|_S_IWRITE),L"无法写入，请更换保存位置");
        file.reset(_wfdopen(fd,L"w+b"));
        if (!file) { _close(fd); DeleteFileW(path.c_str()); throw L"无法写入临时文件"; }
    }
    ~Temporary() { file.reset(); if (!path.empty()) DeleteFileW(path.c_str()); }
    fs::path commit(const fs::path& source) {
        require(fclose(file.release())==0,L"保存失败，请检查磁盘空间");
        for (int n=1;n<=10000;n++) {
            auto suffix=n==1?L"":L" ("+to_wstring(n)+L")";
            auto target=path.parent_path()/(source.stem().wstring()+L"_已清理"+suffix+source.extension().wstring());
            if (MoveFileExW(path.c_str(),target.c_str(),MOVEFILE_WRITE_THROUGH)) {
                path.clear();
                return target;
            }
            auto e=GetLastError();
            require(e==ERROR_ALREADY_EXISTS || e==ERROR_FILE_EXISTS,L"无法保存，请检查文件名或目录权限");
        }
        throw L"重名文件过多";
    }
};

Result run(const fs::path& src,bool save,const fs::path& folder) {
    auto ext=src.extension().wstring();
    CharLowerBuffW(ext.data(),DWORD(ext.size()));
    string main;
    if (ext==L".docx" || ext==L".docm") main="word/document.xml";
    else if (ext==L".pptx" || ext==L".pptm") main="ppt/presentation.xml";
    else if (ext==L".xlsx" || ext==L".xlsm") main="xl/workbook.xml";
    else if (ext==L".doc" || ext==L".ppt" || ext==L".xls") throw L"请先另存为新版 Office 格式";
    else throw L"不支持此文件格式";
    File f(_wfsopen(src.c_str(),L"rb",_SH_DENYWR),fclose);
    require(bool(f),L"无法读取，请关闭文档后重试");
    Zip input;
    input.read(f.get());
    unsigned idx=input.size();
    unordered_set<string> names;
    uint64_t total=0;
    require(input.size()<=100000,L"文档内文件过多");
    for (unsigned i=0; i<input.size(); ++i) {
        auto info=input.stat(i);
        auto name=lower(info.m_filename);
        require(info.m_is_supported && !info.m_is_encrypted,L"加密或不支持的压缩方式");
        require(!name.starts_with("_xmlsignatures/"),L"已跳过带数字签名的文档");
        require(names.insert(name).second,L"文档内有重复条目");
        require(info.m_uncomp_size<=(8ull<<30)-total,L"文档解压后超过 8 GB");
        total+=info.m_uncomp_size;
        if (name=="docprops/custom.xml") idx=i;
    }
    require(names.contains(main) && names.contains("[content_types].xml") && names.contains("_rels/.rels"),
            L"文档结构与扩展名不符");
    if (idx==input.size()) return {State::absent,L"未发现标识",{}};
    string xml=input.xml(idx);
    int count=strip(xml);
    if (!count) return {State::absent,L"未发现标识",{}};
    if (!save) return {State::ready,L"发现 "+to_wstring(count)+L" 项",{},count};

    Temporary temp(folder.empty()?src.parent_path():folder);
    {
        Zip out;
        require(mz_zip_writer_init_cfile(&out.z,temp.file.get(),mz_zip_is_zip64(&input.z)?MZ_ZIP_FLAG_WRITE_ZIP64:0),
                L"无法初始化输出文件");
        for (unsigned i=0; i<input.size(); ++i) {
            bool ok=i==idx
                ? mz_zip_writer_add_mem(&out.z,input.stat(i).m_filename,xml.data(),xml.size(),MZ_BEST_COMPRESSION)
                : mz_zip_writer_add_from_zip_reader(&out.z,&input.z,i);
            require(ok,L"文档写入失败，请检查空间或文件状态");
        }
        require(mz_zip_writer_finalize_archive(&out.z) && fflush(temp.file.get())==0,L"文档写入失败");
    }
    {
        Zip check;
        check.read(temp.file.get());
        require(check.size()==input.size() && mz_zip_validate_archive(&check.z,0),L"输出文档校验失败");
        for (unsigned i=0; i<input.size(); ++i) {
            auto a=input.stat(i), b=check.stat(i);
            require(strcmp(a.m_filename,b.m_filename)==0 && (i==idx ||
                    (a.m_crc32==b.m_crc32 && a.m_uncomp_size==b.m_uncomp_size)),L"输出文档内容不一致");
        }
        auto result=check.xml(idx);
        require(result==xml && !strip(result),L"清理结果未通过复查");
    }
    return {State::saved,L"已清理",temp.commit(src),count};
}
}
Result process(const fs::path& source, bool save, const fs::path& folder) {
    try { return run(source,save,folder); }
    catch (const wchar_t* msg) { return {State::failed,msg,{}}; }
    catch (...) { return {State::failed,L"处理失败，请检查文件",{}}; }
}
}
