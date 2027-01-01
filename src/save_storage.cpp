#include "save_storage.h"
#include "project_paths.h"
#include "save_text_codec.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <ctime>
#include <limits>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif
namespace OpenEXhibit {
namespace fs=std::filesystem;
namespace {
void write(const fs::path& path,const std::vector<uint8_t>& bytes) {
    std::ofstream out(path,std::ios::binary|std::ios::trunc);
    if(!out)throw std::runtime_error("Cannot create "+path.string());
    out.write(reinterpret_cast<const char*>(bytes.data()),std::streamsize(bytes.size()));out.flush();
    if(!out)throw std::runtime_error("Cannot write "+path.string());
}
void replace(const fs::path& source,const fs::path& target) {
#ifdef _WIN32
    if(!MoveFileExW(source.c_str(),target.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
        throw std::runtime_error("Cannot replace "+target.string()+": "+std::to_string(GetLastError()));
#else
    fs::rename(source,target);
#endif
}
bool simple(const std::string& name) {
    return !name.empty()&&name!="."&&name!=".."&&name.find_first_of("/\\:\r\n")==std::string::npos;
}
}
std::vector<uint8_t> readSaveBytes(const std::string& path) {
    std::ifstream in(utf8Path(path),std::ios::binary|std::ios::ate);
    if(!in||in.tellg()<0||in.tellg()>64*1024*1024)throw std::runtime_error("Cannot read save file: "+path);
    std::vector<uint8_t> result(static_cast<size_t>(in.tellg()));in.seekg(0);
    if(!result.empty()&&!in.read(reinterpret_cast<char*>(result.data()),std::streamsize(result.size())))throw std::runtime_error("Save read failed");
    return result;
}
bool recoverSaveTransaction(const std::string& folder,std::string& error) {
    try {
        const auto root=utf8Path(folder),journal=root/".openexhibit-save.pending";
        if(!fs::exists(journal)){error.clear();return true;}
        std::ifstream in(journal);std::string backup,first,second;
        int hadFirst=-1,hadSecond=-1;
        std::getline(in,backup);std::getline(in,first);std::getline(in,second);in>>hadFirst>>hadSecond;
        if(!in||!simple(backup)||!simple(first)||!simple(second)||(hadFirst!=0&&hadFirst!=1)||(hadSecond!=0&&hadSecond!=1))
            throw std::runtime_error("Invalid pending save transaction");
        std::vector<std::pair<std::string,int>> files{{first,hadFirst},{second,hadSecond}};
        // Old two-file journals end here. New autosave journals append an
        // optional third file, keeping recovery compatible with existing saves.
        std::string system;int hadSystem=-1;
        in.ignore(std::numeric_limits<std::streamsize>::max(),'\n');
        if(std::getline(in,system)) {
            if(!simple(system)||system==first||system==second||!(in>>hadSystem)||(hadSystem!=0&&hadSystem!=1))
                throw std::runtime_error("Invalid system file in pending save transaction");
            files.emplace_back(system,hadSystem);
        }
        in.close(); // Windows cannot remove a journal while this stream holds it open.
        const auto old=root/"openexhibit-backups"/backup;
        if(fs::exists(old/"COMMITTED")){fs::remove(journal);error.clear();return true;}
        for(const auto& item:files) {
            if(item.second){write(root/(item.first+".recover"),readSaveBytes((old/item.first).u8string()));replace(root/(item.first+".recover"),root/item.first);}
            else {std::error_code ec;fs::remove(root/item.first,ec);if(ec)throw std::runtime_error(ec.message());}
        }
        fs::remove(journal);error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
bool commitSaveFiles(const std::string& folder,const std::string& snapshotName,const std::vector<uint8_t>& snapshot,
                     const std::string& indexName,const std::vector<uint8_t>& index,std::string& error,
                     const std::string& systemName,const std::vector<uint8_t>& system) {
    bool published=false;
    try {
        if(!simple(snapshotName)||!simple(indexName)||snapshotName==indexName)throw std::runtime_error("Invalid save filenames");
        if(!systemName.empty()&&(!simple(systemName)||systemName==snapshotName||systemName==indexName))
            throw std::runtime_error("Invalid system filename");
        const auto root=utf8Path(folder);
        fs::create_directories(root);
        if(!recoverSaveTransaction(folder,error))return false;
        const auto id=std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        const auto old=root/"openexhibit-backups"/id;fs::create_directories(old);
        const bool hadFirst=fs::exists(root/snapshotName),hadSecond=fs::exists(root/indexName);
        const bool hadSystem=!systemName.empty()&&fs::exists(root/systemName);
        if(hadFirst)fs::copy_file(root/snapshotName,old/snapshotName);
        if(hadSecond)fs::copy_file(root/indexName,old/indexName);
        if(hadSystem)fs::copy_file(root/systemName,old/systemName);
        write(root/(snapshotName+".pending"),snapshot);write(root/(indexName+".pending"),index);
        if(!systemName.empty())write(root/(systemName+".pending"),system);
        std::string record=id+'\n'+snapshotName+'\n'+indexName+'\n'+std::to_string(hadFirst)+' '+std::to_string(hadSecond)+'\n';
        if(!systemName.empty())record+=systemName+'\n'+std::to_string(hadSystem)+'\n';
        write(root/".openexhibit-save.journal",std::vector<uint8_t>(record.begin(),record.end()));
        replace(root/".openexhibit-save.journal",root/".openexhibit-save.pending");published=true;
        replace(root/(snapshotName+".pending"),root/snapshotName);
        replace(root/(indexName+".pending"),root/indexName);
        if(!systemName.empty())replace(root/(systemName+".pending"),root/systemName);
        write(old/"COMMITTED",{});fs::remove(root/".openexhibit-save.pending");
        error.clear();return true;
    }catch(const std::exception& e){
        error=e.what();
        if(published){std::string recovery;if(!recoverSaveTransaction(folder,recovery))error+="; recovery: "+recovery;}
        return false;
    }
}
std::string saveTextToUtf8(const std::string& bytes) {
    if(bytes.empty())return {};
#ifdef _WIN32
    const auto length=bytes.size()&&bytes.back()==0?bytes.size()-1:bytes.size();
    if(!length)return {};
    int n=MultiByteToWideChar(932,MB_ERR_INVALID_CHARS,bytes.data(),int(length),nullptr,0);
    if(!n)throw std::runtime_error("Invalid CP932 save text");
    std::wstring w(n,0);MultiByteToWideChar(932,MB_ERR_INVALID_CHARS,bytes.data(),int(length),w.data(),n);
    n=WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),nullptr,0,nullptr,nullptr);
    std::string result(n,0);WideCharToMultiByte(CP_UTF8,0,w.data(),int(w.size()),result.data(),n,nullptr,nullptr);return result;
#else
    std::string result;const auto length=bytes.back()==0?bytes.size()-1:bytes.size();
    if(!convertSaveText(bytes.substr(0,length),"CP932","UTF-8",result))throw std::runtime_error("Invalid CP932 save text");return result;
#endif
}
std::string saveTextToCp932(const std::string& utf8) {
    if(utf8.empty())return std::string(1,0);
#ifdef _WIN32
    int n=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),nullptr,0);
    if(!n)throw std::runtime_error("Invalid UTF-8 save text");
    std::wstring w(n,0);MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,utf8.data(),int(utf8.size()),w.data(),n);
    BOOL substituted=FALSE;
    n=WideCharToMultiByte(932,WC_NO_BEST_FIT_CHARS,w.data(),int(w.size()),nullptr,0,nullptr,&substituted);
    if(!n||substituted)throw std::runtime_error("Save text cannot be represented in original CP932 encoding");
    std::string result(n,0);WideCharToMultiByte(932,WC_NO_BEST_FIT_CHARS,w.data(),int(w.size()),result.data(),n,nullptr,&substituted);
    if(substituted)throw std::runtime_error("Save text encoding loss");result.push_back(0);return result;
#else
    std::string result;if(!convertSaveText(utf8,"UTF-8","CP932",result))throw std::runtime_error("Save text cannot be represented in original CP932 encoding");
    result.push_back(0);return result;
#endif
}
uint32_t currentSaveTimeKey() {
    const auto now=std::time(nullptr);std::tm value{};
#ifdef _WIN32
    gmtime_s(&value,&now);
#else
    gmtime_r(&now,&value);
#endif
    const auto date=((value.tm_year+1900-1980)<<9)|((value.tm_mon+1)<<5)|value.tm_mday;
    return uint32_t(date)<<16|uint32_t((value.tm_hour<<11)|(value.tm_min<<5)|(value.tm_sec/2));
}
bool commitSaveIndex(const std::string& folder,const std::string& name,const std::vector<uint8_t>& bytes,std::string& error) {
    try{
        if(!simple(name))throw std::runtime_error("Invalid index filename");
        const auto root=utf8Path(folder);
        fs::create_directories(root);
        if(!recoverSaveTransaction(folder,error))return false;
        const auto backup=root/"openexhibit-backups"/std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
        fs::create_directories(backup);if(fs::exists(root/name))fs::copy_file(root/name,backup/name);
        write(root/(name+".pending"),bytes);replace(root/(name+".pending"),root/name);error.clear();return true;
    }catch(const std::exception& e){error=e.what();return false;}
}
}
