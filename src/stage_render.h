#pragma once
#include <array>

namespace stage_render {
inline constexpr int noLayer = -1;

// Mod preference, highest first, after Spore's UI (30). The SDK does not
// reserve these slots for us. Movies, for example, can occupy slot 37.
inline constexpr std::array overlaySlots{38, 37, 36, 35, 34};

template<class RenderQueue, class Layer, class Slots>
int registerFirstFree(RenderQueue& queue, Layer* layer, const Slots& slots){
    for(int slot : slots){
        // RegisterLayer replaces an existing layer and returns void.
        if(queue.Layer(slot))continue;
        queue.RegisterLayer(layer, slot);
        if(queue.Layer(slot) == layer)return slot;
    }
    return noLayer;
}

// The Space map draws straight guide lines and alpha-composited badges
// alongside additive star sprites. Never drop additive or depth-writing geometry.
constexpr bool chartGuide(bool line,bool writesDepth,bool alphaBlend,bool additive,bool cutout){
    if(writesDepth || additive)return false;
    return line || alphaBlend || cutout;
}

enum class Pass { Skip, Keep, Expand };
// The renderer can reuse the stage layer during a square preview pass.
constexpr Pass pass(unsigned backWidth,unsigned backHeight,unsigned width,unsigned height,
                    unsigned x,unsigned y,unsigned viewportWidth,unsigned viewportHeight){
    if(!width || !height || width!=backWidth || height!=backHeight)return Pass::Skip;
    return x || y || viewportWidth!=width || viewportHeight!=height?Pass::Expand:Pass::Keep;
}
}
