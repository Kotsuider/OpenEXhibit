#pragma once
#ifndef _WIN32
#ifdef __ANDROID__
#include "android_platform.h"
#else
#include <iconv.h>
#endif
#include <string>
namespace OpenEXhibit {
inline bool convertSaveText(const std::string& text,const char* from,const char* to,std::string& result){
#ifdef __ANDROID__
    return android::convertText(text,from,to,result);
#else
    const auto converter=iconv_open(to,from);if(converter==iconv_t(-1))return false;
    std::string buffer(text.size()*4+8,'\0');
    char* input=const_cast<char*>(text.data());size_t remaining=text.size();
    char* output=buffer.data();size_t space=buffer.size();
    const auto status=iconv(converter,&input,&remaining,&output,&space);
    iconv_close(converter);
    if(status==size_t(-1)||status!=0||remaining)return false;
    buffer.resize(buffer.size()-space);result=std::move(buffer);return true;
#endif
}
}
#endif
