#define PL_MPEG_IMPLEMENTATION
#include "pl_mpeg.h"
#include "gyu_loader.h"
#include <iostream>
#include <vector>
#include <string>
#include <SDL.h>

int main(int argc, char* argv[]) {
    if (argc >= 2 && std::string(argv[1]) == "test_yuv") {
        if (SDL_Init(SDL_INIT_VIDEO) != 0) return 1;
        SDL_ClearError();
        SDL_Window* win = SDL_CreateWindow("Test", 100, 100, 800, 600, SDL_WINDOW_HIDDEN);
        SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
        SDL_Texture* tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, 800, 600);
        std::cout << "tex: " << tex << std::endl;
        plm_buffer_t *buf = plm_buffer_create_with_filename("E:/Games/Clear/res/g/ev/12/1290.mpg");
        plm_video_t *v = plm_video_create_with_buffer(buf, TRUE);
        plm_frame_t *f = plm_video_decode(v);
        std::vector<uint8_t> rgb(800 * 600 * 4);
        plm_frame_to_argb(f, rgb.data(), 800 * 4);
        int res = SDL_UpdateTexture(tex, nullptr, rgb.data(), 800 * 4);
        std::cout << "SDL_UpdateTexture ARGB result: " << res << ", error: " << SDL_GetError() << std::endl;
        SDL_Quit();
        return 0;
    }

    if (argc >= 3 && std::string(argv[1]).find(".mpg") != std::string::npos) {
        plm_buffer_t *buf = plm_buffer_create_with_filename(argv[1]);
        if (!buf) {
            std::cout << "Failed to open buffer: " << argv[1] << std::endl;
            return 1;
        }
        plm_video_t *v = plm_video_create_with_buffer(buf, TRUE);
        if (!v) {
            std::cout << "Failed to open mpg with plm_video: " << argv[1] << std::endl;
            return 1;
        }
        std::cout << "MPEG ES opened! Size: " << plm_video_get_width(v) << "x" << plm_video_get_height(v) << ", fps: " << plm_video_get_framerate(v) << std::endl;
        int fidx = 0;
        bool found = false;
        while (plm_frame_t *f = plm_video_decode(v)) {
            bool nonBlack = false;
            for (size_t i = 0; i < (size_t)(f->y.width * f->y.height); ++i) {
                if (f->y.data[i] > 30) {
                    nonBlack = true;
                    break;
                }
            }
            if (nonBlack && !found) {
                std::cout << "First non-black frame: " << fidx << std::endl;
                std::vector<uint8_t> rgb(f->width * f->height * 4);
                plm_frame_to_rgba(f, rgb.data(), f->width * 4);
                SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(
                    rgb.data(), f->width, f->height, 32, f->width * 4, SDL_PIXELFORMAT_ABGR8888
                );
                if (surf) {
                    SDL_SaveBMP(surf, argv[2]);
                    SDL_FreeSurface(surf);
                    std::cout << "Saved non-black frame " << fidx << " to " << argv[2] << std::endl;
                }
                found = true;
                break;
            }
            fidx++;
        }
        std::cout << "Total frames scanned: " << fidx << std::endl;
        plm_video_destroy(v);
        SDL_Quit();
        return 0;
    }

    if (argc >= 3) {
        std::string inPath = argv[1];
        std::string outBmp = argv[2];
        OpenEXhibit::GyuImage img;
        if (OpenEXhibit::GyuLoader::loadFromFile(inPath, img)) {
            SDL_Surface* surf = SDL_CreateRGBSurfaceWithFormatFrom(
                img.pixels.data(), img.width, img.height, 32, img.width * 4, SDL_PIXELFORMAT_RGBA32
            );
            if (surf) {
                SDL_SaveBMP(surf, outBmp.c_str());
                SDL_FreeSurface(surf);
                std::cout << "Dumped " << inPath << " to " << outBmp << std::endl;
                return 0;
            }
        }
    }
    return 0;
}
