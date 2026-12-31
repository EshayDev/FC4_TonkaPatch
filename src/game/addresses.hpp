#pragma once

namespace game {
    struct Addresses {
        unsigned char *videoSettings{};
        unsigned char *detectorCall{};
        unsigned char *keyboard{}, *splash{}, *clip{}, *mapSample{}, *mapPan{};
        unsigned char *audioUpdate{}, *audioReset{}, *mouse{}, *rewards{};
        unsigned char *resetPickup{}, *rememberDrop{}, *autoLoot{}, *beginPickup{}, *checkCapacity{}, *endPickup{};
        unsigned char *emptyPickup{}, *capacityExit{};
        unsigned char *attach{}, *visibility{}, *clipReady{}, *animation{}, *detachClip{};
    };

    const Addresses &addresses();
}
