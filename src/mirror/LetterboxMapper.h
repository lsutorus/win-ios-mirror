#pragma once

namespace mirror {

struct PhysicalRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool isValid() const { return width > 0 && height > 0; }
};

// Pure geometry helper matching GStreamer force-aspect-ratio=true in physical pixels.
class LetterboxMapper {
public:
    static PhysicalRect computeActiveRect(int clientWidth, int clientHeight,
                                          int videoWidth, int videoHeight);
};

} // namespace mirror
