#pragma once

#include <SDL.h>
#include <cstdint>
#include <algorithm>
#include <cmath>

namespace OpenEXhibit {

struct CameraRect {
    float x{0.0f};
    float y{0.0f};
    float w{0.0f};
    float h{0.0f};
};

struct CameraSnapshot {
    CameraRect current,start,target;
    uint32_t elapsed{},duration{},shakeDuration{},shakeElapsed{};
    int curve{},amplitude{},frequency{};
    bool moving{},custom{},shaking{};
};
class Camera {
public:
    Camera();
    CameraSnapshot snapshot() const;
    void restore(const CameraSnapshot&);
    ~Camera() = default;

    // Установка видового окна мгновенно (например, из 0x4A)
    void setViewport(float x, float y, float w, float h);

    // Плавное перемещение / зум камеры к целевому окну (из 0x51)
    void moveTo(float dstX, float dstY, float dstW, float dstH, uint32_t durationMs, int curveType = 0);

    // Остановка перемещения (0x52)
    void stop(bool snapToTarget = false);

    // Сброс камеры к полному размеру текстуры (0x53)
    void reset();

    // Тряска экрана (0x88)
    void startShake(uint32_t durationMs, int amplitude = 16, int frequency = 3);
    int getShakeOffsetX() const;
    int getShakeOffsetY() const;

    // Обновление интерполяции по таймеру кадра
    void update(uint32_t deltaMs);

    // Получить итоговый SDL_Rect для обрезки фоновой текстуры (srcRect)
    SDL_Rect getSrcRect(int textureWidth, int textureHeight) const;

    // Геттеры состояния
    uint32_t remainingMs() const { return m_isMoving && m_durationMs > m_elapsedMs ? m_durationMs - m_elapsedMs : 0; }
    bool isMoving() const { return m_isMoving; }
    bool isShaking() const { return m_isShaking; }
    bool hasCustomViewport() const { return m_hasCustomViewport; }
    const CameraRect& getCurrent() const { return m_current; }
    const CameraRect& getTarget() const { return m_target; }

private:
    CameraRect m_current{0.0f, 0.0f, 0.0f, 0.0f};
    CameraRect m_start{0.0f, 0.0f, 0.0f, 0.0f};
    CameraRect m_target{0.0f, 0.0f, 0.0f, 0.0f};

    uint32_t m_elapsedMs{0};
    uint32_t m_durationMs{0};
    int m_curveType{0};
    bool m_isMoving{false};
    bool m_hasCustomViewport{false};

    bool m_isShaking{false};
    uint32_t m_shakeDurationMs{0};
    uint32_t m_shakeElapsedMs{0};
    int m_shakeAmplitude{16};
    int m_shakeFrequency{3};
};

} // namespace OpenEXhibit
