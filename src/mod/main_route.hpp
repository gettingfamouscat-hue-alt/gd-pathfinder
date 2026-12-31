#pragma once
#include "dapath/main_route.hpp"
#include "mod/prelude.hpp"

namespace p1 {

// Copy the layout once, before the search. The planner never reads live
// game objects on a worker thread.
inline dapath::MainRoute readMainRoute(GJBaseGameLayer* layer) {
    std::vector<dapath::RouteObject> objects;
    if (!layer || !layer->m_objects || layer->m_isPlatformer) return {};
    for (auto* o : CCArrayExt<GameObject*>(layer->m_objects)) {
        if (!o || o->m_isDisabled || o->m_isGroupDisabled || o->m_isNoTouch) continue;
        const int type = static_cast<int>(o->m_objectType);
        if (type != 0 && type != 2 && type != 47 && dapath::portalMode(type) < 0) continue;
        objects.push_back({type, o->getPositionX(), o->getPositionY(),
            std::abs(o->m_width * o->getScaleX()), std::abs(o->m_height * o->getScaleY()),
            o->m_groupCount == 0 && !o->m_isGroupDisabledTemp});
    }
    return dapath::MainRoute::build(std::move(objects));
}

} // namespace p1
