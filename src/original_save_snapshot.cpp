#include "original_save_snapshot.h"
#include "project_paths.h"
#include <cstring>
#include <fstream>
#include <limits>
#include <stdexcept>

namespace OpenEXhibit {
namespace {
struct Reader {
    const std::vector<uint8_t>& bytes;
    size_t offset{0};
    size_t remaining() const { return bytes.size()-offset; }
    uint32_t integer() {
        if(remaining()<4)throw std::runtime_error("truncated snapshot integer");
        const auto* p=bytes.data()+offset;offset+=4;
        return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);
    }
    std::string string() {
        const auto size=integer();
        if(size<1||size>remaining())throw std::runtime_error("invalid snapshot string length");
        std::string result(reinterpret_cast<const char*>(bytes.data()+offset),size);offset+=size;
        if(result.back()!=0||result.find('\0')!=size-1)throw std::runtime_error("invalid snapshot string terminator");
        return result;
    }
};
void integer(std::vector<uint8_t>& out,uint32_t value) {
    for(int i=0;i<4;++i)out.push_back(uint8_t(value>>(8*i)));
}
void string(std::vector<uint8_t>& out,const std::string& value) {
    if(value.empty()||value.back()!=0||value.find('\0')!=value.size()-1||value.size()>UINT32_MAX)
        throw std::runtime_error("invalid serialized snapshot string");
    integer(out,uint32_t(value.size()));out.insert(out.end(),value.begin(),value.end());
}
}

bool OriginalSaveSnapshot::parse(const std::vector<uint8_t>& bytes,OriginalSaveSnapshot& output,std::string& error) {
    try{
        Reader reader{bytes};OriginalSaveSnapshot parsed;
        if(reader.string()!=std::string("FCReg\0",6))throw std::runtime_error("expected FCReg signature");
        const auto registerCount=reader.integer();
        if(registerCount>reader.remaining()/4)throw std::runtime_error("truncated register array");
        parsed.registers.reserve(registerCount);
        for(uint32_t i=0;i<registerCount;++i){
            const auto bits=reader.integer();int32_t value;std::memcpy(&value,&bits,4);parsed.registers.push_back(value);
        }
        if(reader.string()!=std::string("FCStrReg\0",9))throw std::runtime_error("expected FCStrReg signature");
        const auto stringCount=reader.integer();
        if(stringCount>reader.remaining()/5)throw std::runtime_error("truncated string-register array");
        parsed.strings.reserve(stringCount);
        for(uint32_t i=0;i<stringCount;++i)parsed.strings.push_back(reader.string());
        parsed.module=reader.string();parsed.engine=reader.string();
        parsed.mediaActive=reader.integer();parsed.mediaFlags=reader.integer();parsed.mediaName=reader.string();
        if(reader.remaining())throw std::runtime_error("unsupported snapshot extension or trailing bytes");
        output=std::move(parsed);error.clear();return true;
    }catch(const std::exception& failure){error=failure.what();return false;}
}

bool OriginalSaveSnapshot::read(const std::string& path,OriginalSaveSnapshot& output,std::string& error) {
    std::ifstream input(utf8Path(path),std::ios::binary|std::ios::ate);
    if(!input){error="cannot open original snapshot";return false;}
    const auto size=input.tellg();
    if(size<0||size>64*1024*1024){error="invalid snapshot file size";return false;}
    std::vector<uint8_t> bytes(static_cast<size_t>(size));input.seekg(0);
    if(!bytes.empty()&&!input.read(reinterpret_cast<char*>(bytes.data()),std::streamsize(bytes.size()))){error="snapshot read failed";return false;}
    return parse(bytes,output,error);
}

std::vector<uint8_t> OriginalSaveSnapshot::serialize() const {
    if(registers.size()>UINT32_MAX||strings.size()>UINT32_MAX)throw std::runtime_error("snapshot array too large");
    std::vector<uint8_t> output;
    string(output,std::string("FCReg\0",6));integer(output,uint32_t(registers.size()));
    for(const auto value:registers){uint32_t bits;std::memcpy(&bits,&value,4);integer(output,bits);}
    string(output,std::string("FCStrReg\0",9));integer(output,uint32_t(strings.size()));
    for(const auto& value:strings)string(output,value);
    string(output,module);string(output,engine);
    integer(output,mediaActive);integer(output,mediaFlags);string(output,mediaName);
    return output;
}
} // namespace OpenEXhibit
