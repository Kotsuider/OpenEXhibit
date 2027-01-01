#include "engine.h"
#ifdef __ANDROID__
#include "android_platform.h"
#endif
#include "script_vm.h"
#include "engine_config.h"
#include <iostream>
#include <string>
#include <filesystem>
#include <sstream>

#ifdef _WIN32
#include <cstdio>
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace {
void openDebugConsole(bool enabled, bool allocate) {
#ifdef _WIN32
    if (!enabled) return;
    if (!AttachConsole(ATTACH_PARENT_PROCESS) && GetLastError() != ERROR_ACCESS_DENIED) {
        if (!allocate || !AllocConsole()) return;
        SetConsoleOutputCP(CP_UTF8);
    }
    const auto bind = [](DWORD id, FILE* stream) {
        const DWORD type = GetFileType(GetStdHandle(id));
        if (type != FILE_TYPE_DISK && type != FILE_TYPE_PIPE) std::freopen("CONOUT$", "w", stream);
    };
    bind(STD_OUTPUT_HANDLE, stdout);
    bind(STD_ERROR_HANDLE, stderr);
#else
    (void)enabled;
    (void)allocate;
#endif
}
}

int main(int argc, char* argv[]) {
    bool bridge=false;
    std::string gameRoot=".",userRoot,script;
    for(int i=1;i<argc;++i) {
        const std::string arg=argv[i];
#ifdef OPENEXHIBIT_DEBUG_BRIDGE
        if(arg=="--debug-bridge"){bridge=true;continue;}
#endif
        if(arg=="--help") {
            openDebugConsole(true, false);
#ifdef OPENEXHIBIT_DEBUG_BRIDGE
            std::cout<<"--debug-bridge starts paused with a local inspection pipe\n";
#endif
            std::cout<<"Usage: OpenEXhibit [--game DIRECTORY] [--user-data DIRECTORY] [SCRIPT.rld]\n";
            return 0;
        }
        if(arg=="--game" || arg=="--user-data") {
            if(i+1>=argc || std::string(argv[i+1]).rfind("--",0)==0) {
                openDebugConsole(true, false);
                std::cerr<<"Missing directory for "<<arg<<'\n';return 1;
            }
            (arg=="--game"?gameRoot:userRoot)=argv[++i];
        } else if(arg.rfind("--",0)==0 || !script.empty()) {
            openDebugConsole(true, false);
            std::cerr<<"Unexpected argument: "<<arg<<'\n';return 1;
        } else script=arg;
    }
    if(!fs::is_directory(gameRoot)) {
        openDebugConsole(true, false);
        std::cerr<<"Game directory does not exist: "<<gameRoot<<'\n';return 1;
    }
    auto& config = OpenEXhibit::EngineConfig::instance();
    config.configurePaths(gameRoot,userRoot);
#ifdef _WIN32
    std::ostringstream startupLog;
    auto* previousOut = std::cout.rdbuf(startupLog.rdbuf());
    auto* previousErr = std::cerr.rdbuf(startupLog.rdbuf());
#endif
#ifdef __ANDROID__
    OpenEXhibit::android::beginSession(userRoot);
#endif
    config.load("ExHIBIT.ini", "OpenExHIBIT.ini");
#ifdef __ANDROID__
    OpenEXhibit::android::applyOptions(config.modernRule, config.modernAnimation);
#endif
#ifdef _WIN32
    std::cout.rdbuf(previousOut);
    std::cerr.rdbuf(previousErr);
#endif
    openDebugConsole(config.debugConsole, true);
#ifdef _WIN32
    if (config.debugConsole) std::cout << startupLog.str();
#endif

    std::cout << "===========================================" << std::endl;
    std::cout << " OpenEXhibit - Visual Novel Engine (SDL2)" << std::endl;
    std::cout << " Universal Bytecode Virtual Machine (RLD)" << std::endl;
    std::cout << "===========================================" << std::endl;

    OpenEXhibit::Engine engine;
    if (!engine.init(config.viewWidth, config.viewHeight, config.title)) {
        std::cerr << "[-] Failed to initialize OpenEXhibit Engine" << std::endl;
        return -1;
    }

    if (!script.empty()) {
        // Direct jump to scenario passed via command line
        engine.changeScene(std::make_unique<OpenEXhibit::ScriptVM>(script));
    } else {
        // Boot Script specified by entry in config (e.g. entry=start -> rld/start.rld)
        std::string bootScript = "rld/" + config.entry + ".rld";
        if (config.entry.find(".rld") != std::string::npos || config.entry.find('/') != std::string::npos || config.entry.find('\\') != std::string::npos) {
            bootScript = config.entry;
        }

        if (config.resolvePath(bootScript).empty()) {
            if (!config.resolvePath("rld/start.rld").empty()) {
                bootScript = "rld/start.rld";
            } else {
                bootScript = "rld/title.rld";
            }
        }
        engine.changeScene(std::make_unique<OpenEXhibit::ScriptVM>(bootScript));
    }

    engine.run(bridge);
    engine.shutdown();

    return 0;
}
