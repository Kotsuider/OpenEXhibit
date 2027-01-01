#pragma once
#include <string>

namespace OpenEXhibit {
class Engine;
class ScriptVM;
class DebugBridge {
public:
    DebugBridge();
    ~DebugBridge();
    DebugBridge(const DebugBridge&)=delete;
    DebugBridge& operator=(const DebugBridge&)=delete;
    bool poll(Engine& engine,ScriptVM& vm,float dt);
private:
    void disconnect();
    void execute(Engine&,ScriptVM&);
    void* pipe{};
    bool connected{},paused{true};
    std::string request,response;
    size_t sent{};
};
}
