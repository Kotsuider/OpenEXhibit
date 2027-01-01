#include "original_save_metadata.h"
#include "project_paths.h"
#include "save_text_codec.h"
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace OpenEXhibit {
namespace {
uint32_t read32(const std::vector<unsigned char>& bytes, size_t& offset) {
    if (offset > bytes.size() || bytes.size()-offset < 4) throw std::runtime_error("truncated integer");
    const auto* p = bytes.data()+offset;
    offset += 4;
    return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
}
bool validUtf8(const std::string& text) {
    for (size_t i=0;i<text.size();) {
        const unsigned char lead=text[i++];
        if (lead<0x80) continue;
        unsigned remaining;uint32_t value,minimum;
        if(lead>=0xc2&&lead<=0xdf){remaining=1;value=lead&31;minimum=0x80;}
        else if(lead>=0xe0&&lead<=0xef){remaining=2;value=lead&15;minimum=0x800;}
        else if(lead>=0xf0&&lead<=0xf4){remaining=3;value=lead&7;minimum=0x10000;}
        else return false;
        if(remaining>text.size()-i)return false;
        while(remaining--){const unsigned char c=text[i++];if((c&0xc0)!=0x80)return false;value=(value<<6)|(c&63);}
        if(value<minimum||value>0x10ffff||(value>=0xd800&&value<=0xdfff))return false;
    }
    return true;
}
bool decode(const std::string& text,std::string& output) {
    if(validUtf8(text)){output=text;return true;}
#ifdef _WIN32
    const int count=MultiByteToWideChar(932,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),nullptr,0);
    if(count>0){
        std::wstring wide(size_t(count),L'\0');
        MultiByteToWideChar(932,MB_ERR_INVALID_CHARS,text.data(),int(text.size()),wide.data(),count);
        const int n=WideCharToMultiByte(CP_UTF8,0,wide.data(),count,nullptr,0,nullptr,nullptr);
        if(n>0){output.resize(size_t(n));WideCharToMultiByte(CP_UTF8,0,wide.data(),count,output.data(),n,nullptr,nullptr);return true;}
    }
#else
    if(convertSaveText(text,"CP932","UTF-8",output))return true;
#endif
    output.clear();return false;
}
}

bool OriginalSaveDatabase::formatTimestamp(uint32_t key,std::string& output) {
    output.clear();
    if(!key)return true;
    const unsigned date=key>>16,time=key&65535;
    const unsigned year=1980+(date>>9),month=(date>>5)&15,day=date&31;
    const unsigned hour=time>>11,minute=(time>>5)&63,second=(time&31)*2;
    const unsigned days[]={0,31,28,31,30,31,30,31,31,30,31,30,31};
    const bool leap=year%4==0&&(year%100!=0||year%400==0);
    if(month<1||month>12||day<1||day>days[month]+(month==2&&leap)||hour>23||minute>59||second>59)
        return false;
    // Display stored calendar fields exactly like key2time; no host timezone conversion.
    std::ostringstream text;text<<std::setfill('0')<<std::setw(2)<<year%100<<'/'<<std::setw(2)<<month
        <<'/'<<std::setw(2)<<day<<' '<<std::setw(2)<<hour<<':'<<std::setw(2)<<minute<<':'<<std::setw(2)<<second;
    output=text.str();return true;
}

OriginalSaveDatabase OriginalSaveDatabase::read(const std::string& path,size_t expectedCount) {
    OriginalSaveDatabase result;result.path=path;
    try {
        std::error_code ec;
        const auto metaPath=utf8Path(path);
        const bool exists=std::filesystem::exists(metaPath,ec);
        if(ec)throw std::runtime_error("cannot inspect metadata path: "+ec.message());
        if(!exists)return result;
        result.state=State::Invalid;
        std::ifstream input(metaPath,std::ios::binary|std::ios::ate);
        if(!input)throw std::runtime_error("cannot open metadata file");
        const auto length=input.tellg();
        if(length<0||length>64*1024*1024)throw std::runtime_error("invalid metadata file size");
        std::vector<unsigned char> bytes(static_cast<size_t>(length));
        input.seekg(0);
        if(!bytes.empty()&&!input.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size())))
            throw std::runtime_error("metadata read failed");
        // Every serialized string includes at least its terminating NUL.
        if(expectedCount>bytes.size()/9)throw std::runtime_error("file shorter than configured slot count");
        std::vector<OriginalSaveEntry> parsed;parsed.reserve(expectedCount);
        size_t offset=0;
        for(size_t i=0;i<expectedCount;++i){
            OriginalSaveEntry item;
            item.timeKey=read32(bytes,offset);
            const size_t size=read32(bytes,offset);
            if(size<1||size>bytes.size()-offset)throw std::runtime_error("invalid memo length at slot "+std::to_string(i));
            item.memoBytes.assign(reinterpret_cast<const char*>(bytes.data()+offset),size);offset+=size;
            if(item.memoBytes.back()!=0||item.memoBytes.find('\0')!=size-1)
                throw std::runtime_error("invalid memo terminator at slot "+std::to_string(i));
            item.textValid=decode(item.memoBytes.substr(0,size-1),item.memo);
            item.timeValid=formatTimestamp(item.timeKey,item.timestamp);
            parsed.push_back(std::move(item));
        }
        if(offset!=bytes.size())throw std::runtime_error("trailing data or configured slot-count mismatch");
        result.entries=std::move(parsed);result.state=State::Ready;
    }catch(const std::exception& error){result.state=State::Invalid;result.error=error.what();result.entries.clear();}
    return result;
}

void OriginalSaveMetadata::reload(const std::string& userFolder,int userCount,int autoCount,int quickCount) {
    const int counts[]={userCount,autoCount,quickCount};
    const char* names[]={"udb","adb","qdb"};
    const char* prefixes[]={"u","a","q"};
    for(size_t i=0;i<m_databases.size();++i){
        const auto folder=std::filesystem::path(userFolder);
        if(counts[i]<0){m_databases[i]={};m_databases[i].state=OriginalSaveDatabase::State::Invalid;
            m_databases[i].error="negative slot count";continue;}
        m_databases[i]=OriginalSaveDatabase::read((folder/names[i]).string(),size_t(counts[i]));
        auto& db=m_databases[i];
        for(size_t j=0;j<db.entries.size();++j){
            std::error_code ec;
            db.entries[j].snapshotPresent=std::filesystem::is_regular_file(folder/(prefixes[i]+std::to_string(j)),ec);
        }
    }
}
const OriginalSaveDatabase& OriginalSaveMetadata::database(OriginalSaveKind kind) const {
    return m_databases.at(static_cast<size_t>(kind));
}
const OriginalSaveEntry* OriginalSaveMetadata::entry(OriginalSaveKind kind,size_t index) const {
    const auto& db=database(kind);
    return db.ready()&&index<db.entries.size()?&db.entries[index]:nullptr;
}
bool OriginalSaveMetadata::hasUsedSlot() const {
    for(const auto& db:m_databases)if(db.ready())for(const auto& item:db.entries)if(item.occupied())return true;
    return false;
}
std::vector<uint8_t> OriginalSaveDatabase::serialize() const {
    std::vector<uint8_t> result;
    auto append=[&](uint32_t value){for(int i=0;i<4;++i)result.push_back(uint8_t(value>>(i*8)));};
    for(const auto& entry:entries){
        const auto bytes=entry.memoBytes.empty()?std::string(1,0):entry.memoBytes;
        if(bytes.back()!=0||bytes.find('\0')!=bytes.size()-1||bytes.size()>UINT32_MAX)throw std::runtime_error("Invalid memo bytes");
        append(entry.timeKey);append(uint32_t(bytes.size()));result.insert(result.end(),bytes.begin(),bytes.end());
    }
    return result;
}
} // namespace OpenEXhibit
