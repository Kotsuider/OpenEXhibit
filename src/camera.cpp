#include "camera.h"
#include <iostream>
#include <stdexcept>

namespace OpenEXhibit {

Camera::Camera() = default;

void Camera::setViewport(float x, float y, float w, float h) {
    m_isMoving = false;
    m_durationMs = 0;
    m_elapsedMs = 0;

    if (w <= 0.0f || h <= 0.0f) {
        m_hasCustomViewport = false;
        m_current = {0.0f, 0.0f, 0.0f, 0.0f};
    } else {
        m_hasCustomViewport = true;
        m_current = {x, y, w, h};
    }
    m_start = m_current;
    m_target = m_current;
}

void Camera::moveTo(float dstX, float dstY, float dstW, float dstH, uint32_t durationMs, int curveType) {
    if (dstW <= 0.0f || dstH <= 0.0f) return;

    if (!m_hasCustomViewport || m_current.w <= 0.0f || m_current.h <= 0.0f) {
        // If no prior viewport was set, start from default full frame (800x600)
        m_current = {0.0f, 0.0f, 800.0f, 600.0f};
        m_hasCustomViewport = true;
    }

    if (durationMs == 0) {
        setViewport(dstX, dstY, dstW, dstH);
        return;
    }

    m_start = m_current;
    m_target = {dstX, dstY, dstW, dstH};
    m_durationMs = durationMs;
    m_elapsedMs = 0;
    m_curveType = curveType;
    m_isMoving = true;
    m_hasCustomViewport = true;
}

void Camera::stop(bool snapToTarget) {
    if (m_isMoving && snapToTarget) {
        m_current = m_target;
    }
    m_isMoving = false;
    m_durationMs = 0;
    m_elapsedMs = 0;
}

void Camera::reset() {
    m_isMoving = false;
    m_durationMs = 0;
    m_elapsedMs = 0;
    m_hasCustomViewport = false;
    m_current = {0.0f, 0.0f, 0.0f, 0.0f};
    m_start = m_current;
    m_target = m_current;
    m_isShaking = false;
    m_shakeDurationMs = 0;
    m_shakeElapsedMs = 0;
}

void Camera::startShake(uint32_t durationMs, int amplitude, int frequency) {
    if (durationMs == 0) {
        m_isShaking = false;
        m_shakeDurationMs = 0;
        m_shakeElapsedMs = 0;
        return;
    }
    m_isShaking = true;
    m_shakeDurationMs = durationMs;
    m_shakeElapsedMs = 0;
    m_shakeAmplitude = (amplitude > 0) ? amplitude : 16;
    m_shakeFrequency = (frequency > 0) ? frequency : 3;
}

int Camera::getShakeOffsetX() const {
    if (!m_isShaking || m_shakeDurationMs == 0) return 0;
    float p = static_cast<float>(m_shakeElapsedMs) / static_cast<float>(m_shakeDurationMs);
    float decay = 1.0f - p;
    float angle = p * static_cast<float>(m_shakeFrequency) * 2.0f * 3.14159265f;
    return static_cast<int>(std::sin(angle) * static_cast<float>(m_shakeAmplitude) * decay);
}

int Camera::getShakeOffsetY() const {
    if (!m_isShaking || m_shakeDurationMs == 0) return 0;
    float p = static_cast<float>(m_shakeElapsedMs) / static_cast<float>(m_shakeDurationMs);
    float decay = 1.0f - p;
    float angle = p * static_cast<float>(m_shakeFrequency) * 2.0f * 3.14159265f;
    return static_cast<int>(std::cos(angle) * (static_cast<float>(m_shakeAmplitude) * 0.5f) * decay);
}

void Camera::update(uint32_t deltaMs) {
    if (m_isShaking) {
        m_shakeElapsedMs += deltaMs;
        if (m_shakeElapsedMs >= m_shakeDurationMs) {
            m_isShaking = false;
            m_shakeDurationMs = 0;
            m_shakeElapsedMs = 0;
        }
    }

    if (!m_isMoving || m_durationMs == 0) return;

    m_elapsedMs += deltaMs;
    float t = static_cast<float>(m_elapsedMs) / static_cast<float>(m_durationMs);
    if (t >= 1.0f) {
        t = 1.0f;
        m_current = m_target;
        m_isMoving = false;
        m_durationMs = 0;
    } else {
        float factor=1.0f;
        switch(m_curveType){
        case 0:factor=t;break;
        case 1:factor=t*t;break;
        case 2:factor=std::sqrt(t);break;
        case 3:factor=m_durationMs>1?std::log(float(std::max(1u,m_elapsedMs)))/std::log(float(m_durationMs)):1.0f;break;
        }

        m_current.x = m_start.x + (m_target.x - m_start.x) * factor;
        m_current.y = m_start.y + (m_target.y - m_start.y) * factor;
        m_current.w = m_start.w + (m_target.w - m_start.w) * factor;
        m_current.h = m_start.h + (m_target.h - m_start.h) * factor;
    }
}

SDL_Rect Camera::getSrcRect(int textureWidth, int textureHeight) const {
    if (!m_hasCustomViewport || m_current.w <= 0.0f || m_current.h <= 0.0f) {
        return SDL_Rect{0, 0, std::min(800, textureWidth), std::min(600, textureHeight)};
    }

    int rx = static_cast<int>(std::round(m_current.x));
    int ry = static_cast<int>(std::round(m_current.y));
    int rw = static_cast<int>(std::round(m_current.w));
    int rh = static_cast<int>(std::round(m_current.h));

    // Preserve the requested aspect ratio at the texture edge. Moving the
    // origin is preferable to shrinking one dimension and stretching the crop.
    rw = std::min(rw > 0 ? rw : textureWidth, textureWidth);
    rh = std::min(rh > 0 ? rh : textureHeight, textureHeight);
    rx = std::clamp(rx, 0, std::max(0, textureWidth - rw));
    ry = std::clamp(ry, 0, std::max(0, textureHeight - rh));

    return SDL_Rect{rx, ry, rw, rh};
}

CameraSnapshot Camera::snapshot() const {
    return {m_current,m_start,m_target,m_elapsedMs,m_durationMs,m_shakeDurationMs,m_shakeElapsedMs,m_curveType,m_shakeAmplitude,m_shakeFrequency,m_isMoving,m_hasCustomViewport,m_isShaking};
}
void Camera::restore(const CameraSnapshot& s){
    for(const auto& r:{s.current,s.start,s.target})for(float v:{r.x,r.y,r.w,r.h})if(!std::isfinite(v)||std::abs(v)>10000000)throw std::runtime_error("Invalid saved camera rectangle");
    if(s.moving&&(!s.duration||s.elapsed>=s.duration||s.target.w<=0||s.target.h<=0))throw std::runtime_error("Invalid saved camera motion");
    if(s.shaking&&(!s.shakeDuration||s.shakeElapsed>=s.shakeDuration))throw std::runtime_error("Invalid saved camera shake");
    if(std::abs(int64_t(s.amplitude))>1000000||std::abs(int64_t(s.frequency))>1000000)throw std::runtime_error("Invalid saved camera shake parameters");
    m_current=s.current;m_start=s.start;m_target=s.target;m_elapsedMs=s.elapsed;m_durationMs=s.duration;
    m_shakeDurationMs=s.shakeDuration;m_shakeElapsedMs=s.shakeElapsed;m_curveType=s.curve;
    m_shakeAmplitude=s.amplitude;m_shakeFrequency=s.frequency;m_isMoving=s.moving;m_hasCustomViewport=s.custom;m_isShaking=s.shaking;
}
} // namespace OpenEXhibit
