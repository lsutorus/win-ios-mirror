#include "mirror/LetterboxMapper.h"

#include <algorithm>
#include <cmath>

namespace mirror {

PhysicalRect LetterboxMapper::computeActiveRect(int clientWidth, int clientHeight,
                                                int videoWidth, int videoHeight) {
    if (clientWidth <= 0 || clientHeight <= 0) {
        return {};
    }
    if (videoWidth <= 0 || videoHeight <= 0) {
        return {0, 0, clientWidth, clientHeight};
    }

    const double clientAspect = static_cast<double>(clientWidth) / static_cast<double>(clientHeight);
    const double videoAspect = static_cast<double>(videoWidth) / static_cast<double>(videoHeight);

    int activeW = clientWidth;
    int activeH = clientHeight;

    if (videoAspect > clientAspect) {
        // Video is wider than viewport: pillar-free, letterbox top/bottom.
        activeW = clientWidth;
        activeH = static_cast<int>(std::lround(static_cast<double>(clientWidth) / videoAspect));
    } else {
        // Video is taller than viewport: letterbox-free, pillarbox left/right.
        activeH = clientHeight;
        activeW = static_cast<int>(std::lround(static_cast<double>(clientHeight) * videoAspect));
    }

    activeW = std::clamp(activeW, 1, clientWidth);
    activeH = std::clamp(activeH, 1, clientHeight);

    const int offsetX = (clientWidth - activeW) / 2;
    const int offsetY = (clientHeight - activeH) / 2;

    return {offsetX, offsetY, activeW, activeH};
}

} // namespace mirror
