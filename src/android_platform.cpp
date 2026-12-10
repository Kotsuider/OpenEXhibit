#include "android_platform.h"
#include <SDL_system.h>
#include <jni.h>
#include <cstdio>
#include <unistd.h>
#include <iostream>
namespace OpenEXhibit::android {
namespace {
jclass bridge(JNIEnv* env) {
    // SDL caches the Activity class through its application class loader.
    auto activity = static_cast<jobject>(SDL_AndroidGetActivity());
    if (!activity) return nullptr;
    auto cls = env->GetObjectClass(activity);
    env->DeleteLocalRef(activity);
    return cls;
}
}
void beginSession(const std::string& userRoot) {
    const auto log = userRoot + "/engine.log";
    std::freopen(log.c_str(), "w", stdout);
    dup2(fileno(stdout), fileno(stderr));
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::setvbuf(stderr, nullptr, _IONBF, 0);
}
void applyOptions(bool& rule, bool& animation) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    auto cls = bridge(env); if (!cls) return;
    auto method = env->GetStaticMethodID(cls, "graphicsOptions", "()I");
    if (method) {
        const int flags = env->CallStaticIntMethod(cls, method);
        if (flags & 4) rule = (flags & 1) != 0;
        if (flags & 8) animation = (flags & 2) != 0;
    }
    if (env->ExceptionCheck()) env->ExceptionClear();
    env->DeleteLocalRef(cls);
}
bool convertText(const std::string& input, const char* from, const char* to, std::string& result) {
    auto* env = static_cast<JNIEnv*>(SDL_AndroidGetJNIEnv());
    if (!env || input.size() > 0x7fffffff) return false;
    auto cls = bridge(env); if (!cls) return false;
    auto method = env->GetStaticMethodID(cls, "convertEncoding", "([BLjava/lang/String;Ljava/lang/String;)[B");
    auto bytes = env->NewByteArray(static_cast<jsize>(input.size()));
    auto source = env->NewStringUTF(from); auto dest = env->NewStringUTF(to);
    if (bytes) env->SetByteArrayRegion(bytes,0,static_cast<jsize>(input.size()),reinterpret_cast<const jbyte*>(input.data()));
    auto output = method && bytes ? static_cast<jbyteArray>(env->CallStaticObjectMethod(cls,method,bytes,source,dest)) : nullptr;
    bool ok = output && !env->ExceptionCheck();
    if (env->ExceptionCheck()) env->ExceptionClear();
    if (ok) {
        result.resize(env->GetArrayLength(output));
        env->GetByteArrayRegion(output,0,static_cast<jsize>(result.size()),reinterpret_cast<jbyte*>(result.data()));
    }
    if(output)env->DeleteLocalRef(output);
    if(bytes)env->DeleteLocalRef(bytes);
    env->DeleteLocalRef(source);env->DeleteLocalRef(dest);env->DeleteLocalRef(cls);
    return ok;
}
}
