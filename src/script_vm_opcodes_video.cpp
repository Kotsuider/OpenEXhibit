#include "script_vm.h"
#include "script_vm_internal.h"
#include "engine.h"
#include "engine_config.h"
#include "save_storage.h"
#include "gyu_loader.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace OpenEXhibit {
using namespace vm_detail;

void ScriptVM::executeVideoOpcode(const RldOpcode& op) {
    switch (op.op) {
        case 0x70: { // MOVIE_PLAY_BLOCK
            bool started = false;
            if (!op.args.empty() && m_engine) {
                int movieId = op.args[0];
                m_gameState.recordExperience(0, movieId);
                std::string path = findMoviePath(movieId);
                if (!path.empty()) {
                    std::cout << "[*] [ScriptVM] Video playback (blocking) requested: " << path << std::endl;
                    m_videoPlayer.open(path, m_engine->getRenderer());
                    if (m_videoPlayer.isPlaying()) {
                        m_vmState = VmState::WaitingVideo;
                        started = true;
                    }
                } else {
                    std::cerr << "[-] [ScriptVM] Movie not found: " << movieId << std::endl;
                }
            }
            if (!started) {
                m_ip++;
            }
            break;
        }

        case 0x71: { // VIDEO_LOAD_PLAY
            if (!op.strs.empty() && m_engine) {
                std::string path = resolvePath(op.strs[0]);
                if (!path.empty()) {
                    std::cout << "[*] [ScriptVM] Video playback requested: " << path << std::endl;
                    m_videoPlayer.open(path, m_engine->getRenderer());
                } else {
                    std::cerr << "[-] [ScriptVM] Video file not found: " << op.strs[0] << std::endl;
                }
            }
            m_ip++;
            break;
        }

        case 0x72: { // VIDEO_WAIT
            if (m_videoPlayer.isPlaying()) {
                m_vmState = VmState::WaitingVideo;
            } else {
                m_ip++;
            }
            break;
        }

        default: break; // Dispatch assigns only this subsystem's opcodes.
    }
}
} // namespace OpenEXhibit
