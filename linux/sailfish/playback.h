#pragma once

#include "image.h"
#include <algorithm>

// The SDL target dispatches JSX attributes but doesn't advance animated
// images. Drive Live's single background on the UI thread before refresh.
static void advanceLiveBackground(gea::embedded::ui::Tree &tree, uint32_t now)
{
    static uint32_t previous = now;
    const auto elapsed = std::min<uint32_t>(now - previous, 100);
    previous = now;
    for (int i = 0; i < tree.nodeCount(); ++i) {
        const auto &node = tree.node(i);
        if (node.type != gea::embedded::ui::NodeType::Image || node.image_id < 0) continue;
        const char *playing = tree.getAttribute(i, "playing");
        if (!playing || std::strcmp(playing, "true") != 0) continue;
        if (gea::framework::graphics::ImageStore::instance().advance(node.image_id, elapsed))
            markNodeFullyDirty(tree, i);
    }
}
