#include "Blood.h"

#include "PedJump.h"

#include <bit>
#include <cmath>
#include <limits>

namespace sa {
namespace {

constexpr float B(std::uint32_t bits) { return std::bit_cast<float>(bits); }

constexpr float kRand1 = B(0x38D1B717u);        // 0x858FC4: 0.0001
constexpr float kOne = B(0x3F800000u);          // 0x858624

// _ftol (0x821B40): truncation; out of range gives 0x80000000.
std::int32_t Ftol(float v) {
    if (!(v > -2147483648.0f && v < 2147483648.0f)) {
        return std::numeric_limits<std::int32_t>::min();
    }
    return static_cast<std::int32_t>(v);
}

// FILD of an unsigned value: the signed load plus 2^32 when the top bit is set (0x858C54).
float UnsignedToFloat(std::uint32_t v) {
    float f = static_cast<float>(static_cast<std::int32_t>(v));
    if (static_cast<std::int32_t>(v) < 0) {
        f = f + 4294967296.0f;
    }
    return f;
}

float RandUnit(BloodWorld& world) { return static_cast<float>(world.rand() % 10000) * kRand1; }

}

bool FadeStaticShadow(StaticShadowStore& shadow, const Vector3& camera) {
    const float dy = shadow.position.y - camera.y;
    const float dx = shadow.position.x - camera.x;
    const float distance2 = dy * dy + dx * dx;
    const float draw = shadow.drawDistance;
    if (!(draw * draw > distance2)) {
        // 0x70BA66: out of range is "stored" without a slot, unless the draw distance is 0.
        return draw == 0.0f;
    }
    if (draw == 0.0f) {
        return true;
    }
    const float distance = std::sqrt(distance2);
    const float start = draw * B(0x3F400000u); // 0x858F34: 0.75
    if (distance < start) {
        return true;
    }
    // 0x70BA9A: 1 - (distance - 0.75 d) * (4 / d), applied to the intensity and the colour.
    const float f = kOne - (distance - start) * (B(0x40800000u) / draw);
    shadow.intensity = static_cast<std::int16_t>(Ftol(static_cast<float>(shadow.intensity) * f));
    shadow.red = static_cast<std::uint8_t>(Ftol(static_cast<float>(shadow.red) * f));
    shadow.green = static_cast<std::uint8_t>(Ftol(static_cast<float>(shadow.green) * f));
    shadow.blue = static_cast<std::uint8_t>(Ftol(static_cast<float>(shadow.blue) * f));
    return true;
}

bool StaticShadows::Store(const StaticShadowStore& in, const Vector3& camera, std::uint32_t timeInMilliseconds) {
    StaticShadowStore shadow = in;
    if (!FadeStaticShadow(shadow, camera)) {
        return true;
    }
    std::int32_t slot = 0;
    while (slot < kCount && !(slots[slot].shadow.id == shadow.id && slots[slot].used)) {
        ++slot;
    }
    if (slot < kCount) {
        // 0x70BC49: the same source. Kept as it is within upDistance in x and y, or within 5 cm
        // in x and y, 2 m in z and with the same axes; otherwise its polygons are made again.
        Slot& s = slots[slot];
        const float dx = std::fabs(shadow.position.x - s.shadow.position.x);
        const float dy = std::fabs(shadow.position.y - s.shadow.position.y);
        const float dz = std::fabs(shadow.position.z - s.shadow.position.z);
        const float close = B(0x3D4CCCCDu); // 0x858C28: 0.05
        const bool keep = (dx < shadow.upDistance && dy < shadow.upDistance) ||
                          (dx < close && dy < close && dz < B(0x40000000u) && shadow.frontX == s.shadow.frontX &&
                           shadow.frontY == s.shadow.frontY && shadow.sideX == s.shadow.sideX &&
                           shadow.sideY == s.shadow.sideY);
        if (keep) {
            // 0x70BD1C: the look and the time; the place and the polygons stay.
            s.shadow.type = shadow.type;
            s.shadow.texture = shadow.texture;
            s.shadow.intensity = shadow.intensity;
            s.shadow.red = shadow.red;
            s.shadow.green = shadow.green;
            s.shadow.blue = shadow.blue;
            s.shadow.zDistance = shadow.zDistance;
            s.shadow.scale = shadow.scale;
            s.shadow.temporary = shadow.temporary;
            s.time = timeInMilliseconds;
            s.rendered = true;
            return true;
        }
        s.used = false; // CStaticShadow::Free (0x707670), then the new store in the same slot
    } else {
        slot = 0;
        while (slot < kCount && slots[slot].used) {
            ++slot;
        }
        if (slot >= kCount) {
            return true; // 0x70BB6B: no free slot is no failure
        }
    }
    Slot& s = slots[slot];
    s.shadow = shadow;
    s.time = timeInMilliseconds;
    s.rendered = true;
    s.used = generatePolys ? generatePolys(slot, shadow) : true;
    return s.used;
}

void StaticShadows::Update(std::uint32_t timeInMilliseconds) {
    for (Slot& s : slots) {
        if (s.used && !s.rendered && (!s.shadow.temporary || s.time + 5000u < timeInMilliseconds)) {
            s.used = false;
            s.shadow.id = 0;
        }
        s.rendered = false;
    }
}

void PermanentShadows::Add(std::uint8_t type, std::int32_t texture, const Vector3& position, float frontX,
                           float frontY, float sideX, float sideY, std::int16_t intensity, std::uint8_t red,
                           std::uint8_t green, std::uint8_t blue, float zDistance, std::uint32_t lifeTime, float scale,
                           std::uint32_t timeInMilliseconds) {
    std::int32_t slot = 0;
    while (slot < kCount && shadows[slot].type != shadow_type::None) {
        ++slot;
    }
    if (slot >= kCount) {
        // 0x707004: the oldest (unsigned creation time) of the stains under 0.5 m each way.
        const float limit = B(0x3E800000u); // 0x858C84: 0.25
        std::uint32_t oldest = 0xFFFFFFFFu;
        for (std::int32_t i = 0; i < kCount; ++i) {
            const PermanentShadow& s = shadows[i];
            if (s.frontY * s.frontY + s.frontX * s.frontX < limit && s.sideY * s.sideY + s.sideX * s.sideX < limit &&
                s.creationTime < oldest) {
                slot = i;
                oldest = s.creationTime;
            }
        }
        if (slot >= kCount) {
            return;
        }
    }
    PermanentShadow& s = shadows[slot];
    s.type = type;
    s.texture = texture;
    s.position = position;
    s.frontX = frontX;
    s.frontY = frontY;
    s.sideX = sideX;
    s.sideY = sideY;
    s.intensity = intensity;
    s.red = red;
    s.green = green;
    s.blue = blue;
    s.zDistance = zDistance;
    s.lifeTime = lifeTime;
    s.scale = scale;
    s.creationTime = timeInMilliseconds;
}

void PermanentShadows::Update(std::uint32_t timeInMilliseconds, const Vector3& camera, StaticShadows& stored) {
    for (std::int32_t i = 0; i < kCount; ++i) {
        PermanentShadow& s = shadows[i];
        if (s.type == shadow_type::None) {
            continue;
        }
        const std::uint32_t elapsed = timeInMilliseconds - s.creationTime;
        if (elapsed < s.lifeTime) {
            StaticShadowStore store;
            store.id = 0x10000u + static_cast<std::uint64_t>(i); // the slot's address in the executable
            store.type = s.type;
            store.texture = s.texture;
            store.position = s.position;
            store.frontX = s.frontX;
            store.frontY = s.frontY;
            store.sideX = s.sideX;
            store.sideY = s.sideY;
            store.zDistance = s.zDistance;
            store.scale = kOne;
            store.drawDistance = B(0x42200000u); // 40
            const std::uint32_t full = (s.lifeTime * 3u) >> 2;
            if (elapsed < full) {
                store.intensity = s.intensity;
                store.red = s.red;
                store.green = s.green;
                store.blue = s.blue;
            } else {
                // 0x70C9B9: 1 - (elapsed - 3/4 life) / (life / 4).
                const float f = kOne - UnsignedToFloat(elapsed - full) / UnsignedToFloat(s.lifeTime >> 2);
                store.blue = static_cast<std::uint8_t>(Ftol(static_cast<float>(s.blue) * f));
                store.green = static_cast<std::uint8_t>(Ftol(static_cast<float>(s.green) * f));
                store.red = static_cast<std::uint8_t>(Ftol(static_cast<float>(s.red) * f));
                store.intensity = static_cast<std::int16_t>(
                    Ftol(static_cast<float>(static_cast<std::uint16_t>(s.intensity)) * f));
            }
            if (stored.Store(store, camera, timeInMilliseconds) || s.type == 8) {
                continue;
            }
        }
        s.type = shadow_type::None;
    }
}

void AddBlood(BloodState& state, const Vector3& point, const Vector3& direction, std::int32_t count, float brightness,
              BloodWorld& world) {
    if (!world.blood) {
        return;
    }
    const float cx = world.camera.x - point.x;
    const float cy = world.camera.y - point.y;
    const float cz = world.camera.z - point.z;
    if (cx * cx + cy * cy + cz * cz > B(0x441C4000u)) { // 0x85A6E8: 625, 25 m
        return;
    }
    // FxPrtMult_c(0.5, 0, 0, 1, 0.8, 0, 0.8): dark red.
    fx::ParticleMult mult;
    mult.colour = {B(0x3F000000u), 0.0f, 0.0f, kOne};
    mult.size = B(0x3F4CCCCDu);
    mult.rotation = 0.0f;
    mult.life = B(0x3F4CCCCDu);
    const float spread = B(0x3FC00000u); // 0x858CE8: 1.5
    for (std::int32_t i = count; i > 0; --i) {
        mult.size = RandUnit(world) * B(0x3E99999Au) + B(0x3F333333u); // * 0.3 + 0.7
        Vector3 velocity{direction.x * spread, direction.y * spread, direction.z * spread};
        float r = RandUnit(world);
        velocity.x = (r + r - kOne) + velocity.x;
        r = RandUnit(world);
        velocity.y = (r + r - kOne) + velocity.y;
        r = RandUnit(world);
        velocity.z = (r + r - kOne) + velocity.z;
        if (world.addParticle) {
            world.addParticle(point, velocity, mult, brightness);
        } else {
            world.rand(); // FxSystem_c::AddParticle's own rand
        }
    }
    // 0x49ECA2: half a metre along the direction, 0.1 m either way, 1 m up.
    const float half = B(0x3F000000u);
    Vector3 at{direction.x * half + point.x, direction.y * half + point.y, direction.z * half + point.z};
    const float jitter = B(0x3E4CCCCDu), offset = B(0x3DCCCCCDu);
    at.x = (RandUnit(world) * jitter - offset) + at.x;
    at.y = (RandUnit(world) * jitter - offset) + at.y;
    at.z = at.z + kOne;
    ++state.bloodPoolsCount;
    const std::uint32_t which = state.bloodPoolsCount & 7u;
    if (which != 5 && which != 2) {
        return;
    }
    const float size = which == 5 ? B(0x3DCCCCCDu) : B(0x3E4CCCCDu); // 0.1, 0.2
    const std::uint32_t life = static_cast<std::uint32_t>((world.rand() & 0xFFF) + (which == 5 ? 2000 : 8000));
    if (world.shadows) {
        world.shadows->Add(shadow_type::Default, shadow_texture::BloodPool, at, size, 0.0f, 0.0f, -size, 255, 200, 0,
                           0, B(0x40800000u), life, kOne, world.timeInMilliseconds);
    }
}

void ProcessDeadPedBlood(DeadPedBlood& task, std::uint64_t id, const Vector3& position, std::uint32_t timeInMilliseconds,
                         std::uint32_t previousTimeInMilliseconds, bool blood,
                         const std::function<bool(const Vector3&, float&)>& waterLevel, PermanentShadows& shadows,
                         const Vector3& camera, StaticShadows& stored) {
    if (!blood || task.drowned) {
        return;
    }
    const std::uint32_t elapsed = timeInMilliseconds - task.deathTime;
    if (!(elapsed > 2000u) || task.poolDone) {
        return;
    }
    const std::uint32_t growing = elapsed - 2000u;
    if (growing <= timeInMilliseconds - previousTimeInMilliseconds) {
        // 0x6309D9: the first frame of the pool: none under water.
        float level = 0.0f;
        if (waterLevel && waterLevel(position, level) && position.z < level) {
            task.poolDone = true;
            return;
        }
    }
    if (growing < 5000u) {
        // 0x630A2B: a static shadow growing 0.15 m a second.
        const float t = UnsignedToFloat(growing);
        StaticShadowStore store;
        store.id = id;
        store.type = shadow_type::Default;
        store.texture = shadow_texture::BloodPool;
        store.position = position;
        store.frontX = t * B(0x391D4952u);  // 0x86DECC: 0.00015
        store.frontY = 0.0f;
        store.sideX = 0.0f;
        store.sideY = B(0xB91D4952u) * t;   // 0x86DEC8: -0.00015
        store.intensity = 255;
        store.red = 200;
        store.zDistance = B(0x40800000u);
        store.scale = kOne;
        store.drawDistance = B(0x42200000u);
        stored.Store(store, camera, timeInMilliseconds);
        return;
    }
    const float size = B(0x3F400001u); // 0x85B900: 0.75000006
    shadows.Add(shadow_type::Default, shadow_texture::BloodPool, position, size, 0.0f, 0.0f, -size, 255, 200, 0, 0,
                B(0x40800000u), 40000u, kOne, timeInMilliseconds);
    task.poolDone = true;
}

void ProcessDeadPedBody(DeadPedBlood& task, PedPhysicsState& ped, bool targetedByPlayer) {
    if (task.firstFrame) {
        ped.pedState = 0x37; // CPed::SetPedState(PEDSTATE_DEAD)
        task.firstFrame = false;
        task.wasStanding = (ped.pedFlags[0] & (PedFlag::kIsStanding | PedFlag::kWasStanding)) != 0;
        if (!task.drowned && ped.standingOnEntity < 0 && !targetedByPlayer) {
            ped.entityFlags &= ~PedEntityFlag::kUsesCollision; // 0x6306FF
        }
        ped.health = 0.0f;
    }
    if (task.drowned && ped.IsStanding()) {
        // 0x6307C0: a drowned body back on the ground (its GETUP_FRONT blend is not ported).
        ped.entityFlags &= ~PedEntityFlag::kUsesCollision;
        task.drowned = false;
    } else if ((ped.entityFlags & PedEntityFlag::kUsesCollision) != 0 && !task.drowned && ped.IsStanding() &&
               ped.standingOnEntity < 0 && !targetedByPlayer) {
        ped.entityFlags &= ~PedEntityFlag::kUsesCollision; // 0x630847
    }
    if (!task.drowned) {
        ped.moveSpeed = {0.0f, 0.0f, 0.0f}; // 0x630EC5 (and m_pedIK's slope flag)
    } else {
        ped.pedFlags[0] &= ~(PedFlag::kIsStanding | PedFlag::kWasStanding);
    }
}


// --- Bloody footprints -----------------------------------------------------------------------

void MarkBloodyFootprints(const DeadPedBlood& task, const Vector3& body, std::uint32_t timeInMilliseconds, bool blood,
                          std::span<PedPhysicsState* const> scanned) {
    if (!blood || task.drowned) { // 0x630939 CLocalisation::Blood, 0x63094A the task's bit 2
        return;
    }
    // 0x630954: the pool's radius; the elapsed time is unsigned (FILD plus 2^32).
    const std::uint32_t elapsed = timeInMilliseconds - task.deathTime;
    float radius = 0.0f;
    if (elapsed < 2000u) {
        radius = 0.0f;
    } else if (elapsed > 7000u) {
        radius = B(0x3F400001u); // 0x85B900: 0.75000006
    } else {
        radius = UnsignedToFloat(elapsed - 2000u) * B(0x391D4952u); // 0x86DECC: 0.00015
    }
    // 0x63099D: the sixteen slots of CPedIntelligence's ped scanner (+0x130), eight a pass.
    for (PedPhysicsState* ped : scanned) {
        if (!ped) {
            continue;
        }
        const float dx = ped->matrix.position.x - body.x;
        const float dy = ped->matrix.position.y - body.y;
        const float dz = ped->matrix.position.z - body.z;
        const float distance2 = dx * dx + (dz * dz + dy * dy);
        if (radius * radius > distance2) { // 0x630A0F: test ah, 0x41
            ped->pedFlags[0] |= PedFlag::kDoBloodyFootprints;
            ped->deathTime = 200;
        }
    }
}

void TickBloodyFootprints(PedPhysicsState& ped) {
    // 0x5E585D: an unsigned count in 1..299 runs down.
    if ((ped.pedFlags[0] & PedFlag::kDoBloodyFootprints) == 0 || ped.deathTime == 0 || ped.deathTime >= 300u) {
        return;
    }
    --ped.deathTime;
    if (ped.deathTime == 0) {
        ped.pedFlags[0] &= ~PedFlag::kDoBloodyFootprints;
    }
}

namespace {

// The stain of one foot: 0.2 m along the ped's forward from the bone, 0.1 m down; the stain's
// front is the ped's forward * 0.26, its side the ped's right * 0.14.
void FootStain(const PedPhysicsState& ped, const Vector3& bone, std::uint8_t red, PermanentShadows& shadows,
               std::uint32_t timeInMilliseconds) {
    const Vector3& f = ped.matrix.forward;
    const Vector3& r = ped.matrix.right;
    const float ahead = B(0x3E4CCCCDu); // 0x858CC4: 0.2
    const Vector3 at{f.x * ahead + bone.x, bone.y + f.y * ahead, f.z * ahead + (bone.z - B(0x3DCCCCCDu))};
    const float front = B(0x3E851EB8u); // 0x86C338: 0.26
    const float side = B(0x3E0F5C29u);  // 0x86C33C: 0.14
    shadows.Add(shadow_type::Default, shadow_texture::BloodPool, at, f.x * front, f.y * front, r.x * side, r.y * side, 255,
                red, 0, 0, B(0x40800000u), 3000u, kOne, timeInMilliseconds);
}

// The count after the stains: at most `cost` left clears the feet.
void SpendFootprints(PedPhysicsState& ped, std::uint32_t cost) {
    if (ped.deathTime > cost) {
        ped.deathTime -= cost;
    } else {
        ped.deathTime = 0;
        ped.pedFlags[0] &= ~PedFlag::kDoBloodyFootprints;
    }
}

}

void BloodyFootprint(PedPhysicsState& ped, const Vector3& footBone, bool prerendered, bool blood,
                     PermanentShadows& shadows, std::uint32_t timeInMilliseconds) {
    // 0x5E5386: bCalledPreRender, not bOffscreen.
    if (!prerendered || (ped.pedFlags[0] & PedFlag::kDoBloodyFootprints) == 0 || !blood) {
        return;
    }
    FootStain(ped, footBone, 200, shadows, timeInMilliseconds); // 0x5E54C1
    SpendFootprints(ped, 20u);                                  // 0x5E54C6
}

void JumpBloodyFootprints(PedPhysicsState& ped, const Vector3& leftFoot, const Vector3& rightFoot, bool blood,
                          PermanentShadows& shadows, std::uint32_t timeInMilliseconds) {
    if ((ped.pedFlags[0] & PedFlag::kDoBloodyFootprints) == 0 || !blood) { // 0x679D63
        return;
    }
    FootStain(ped, leftFoot, 255, shadows, timeInMilliseconds);  // 0x679EDD
    FootStain(ped, rightFoot, 255, shadows, timeInMilliseconds); // 0x679FD3
    SpendFootprints(ped, 40u);                                   // 0x679FD8
}

void AffectColourWithLighting(std::uint8_t type, std::uint8_t lighting, float dnBalance, std::uint8_t red,
                              std::uint8_t green, std::uint8_t blue, std::uint8_t& outRed, std::uint8_t& outGreen,
                              std::uint8_t& outBlue) {
    float factor = B(0x3F800000u); // 0x858624
    if (type != 2) {
        const float dayNight = (factor - dnBalance) * B(0x3F19999Au) + B(0x3ECCCCCDu); // 0.6, 0.4
        const float third = B(0x3D088889u);                                            // 0x858F10: 1/30
        const float day = static_cast<float>(lighting & 0xF) * third * (B(0x3F800000u) - dnBalance);
        const float lit = (static_cast<float>(lighting >> 4) * third * dnBalance + day) * B(0x3F333333u) +
                          B(0x3E99999Au); // 0.7, 0.3
        // fcom; test ah, 5; jnp: the day and night term only when it is below (unordered: lit).
        factor = dayNight < lit ? dayNight : lit;
    }
    outRed = static_cast<std::uint8_t>(Ftol(static_cast<float>(red) * factor));
    outGreen = static_cast<std::uint8_t>(Ftol(static_cast<float>(green) * factor));
    outBlue = static_cast<std::uint8_t>(Ftol(static_cast<float>(blue) * factor));
}

}
