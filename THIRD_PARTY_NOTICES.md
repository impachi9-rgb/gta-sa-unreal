# Source attribution

gta-reversed, revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`
(https://github.com/gta-reversed/gta-reversed), whose headers credit Plugin-SDK / GTA Community
(https://github.com/DK22Pac/plugin-sdk), served as a map of names, addresses and structure
layouts. No code of it remains in the port: every file named below was written from the
gta_sa.exe 1.0 US instructions, and the parts that once followed upstream's text were rewritten and
are checked against the executable by Unicorn oracles. docs/notes/gta-reversed-provenance.ru.md
gives the verdict and the evidence per file; the hashes below record which upstream sources each
part consulted.

CClock (the game clock) was rewritten from the
gta_sa.exe 1.0 US instructions (0x52CD90..0x52D18F) and is checked against the executable by
`tools/prepare_clock_exe_oracle.py` (docs/notes/gta-reversed-provenance.ru.md).

`Weather.h` and `Weather.cpp` port CWeather from the gta_sa.exe 1.0 US
disassembly (0x72A480..0x72C890, 0x72B630, 0x417610 and 0x59C910), using the
same gta-reversed revision as the map of names and structure:

- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Weather.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Weather.h
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Data/Weather.def.h

The weather lists, wind tables and heat-haze defaults were read from the
executable (the lists are one byte per entry there). Where upstream differs
from the executable the port follows the executable: lightning chances test
raw rand() bits (`& 255 < 24`, `< 200`, `& 1`), lightning and heat haze test
`CGame::currArea == 0`, rain and sandstorm step by a full step or snap when
closer than one, the hour interpolation, traffic lights and tunnel distance
multiply by stored constants instead of dividing, and the wind uses the exact
float PI. Arithmetic assumes the x87 single-precision mode RenderWare sets in
`_rwD3D9CameraBeginUpdate`; that mode was not traced in the executable. The
port injects clock, timer, camera, cull-zone, area, timecycle and random
state, returns thunder and pad-shake requests instead of calling audio and
CPad, and leaves out AddRain, sandstorm particles and rain streaks
(presentation; AddRain's StreamAfterRainTimer only feeds the streamer).

The optional differential test compiles upstream Weather.cpp with owned
header storage, stub services and the particle functions removed, applies the
executable interpolation constant, and compares the fields upstream gets right
over 40,000 operations. Rain, lightning, wind direction, traffic lights,
headlight spectrum and tunnelness differ from upstream by design and are
checked against the disassembly in `tests/weather_behavior.cpp`.

| File | SHA-256 |
| --- | --- |
| Weather.cpp | `4260a7a8a92827e4fdd73cbb6c36741561ceaca8a4bc084c58e09018594b6266` |
| Weather.h | `d335245eac25b434cfdec3e0954afd9df63d6489ef12cfde6b7de164b6fa76c0` |
| Data/Weather.def.h | `7f99de9dfc85bf3d36408999f13032eebb1f96861094f41566df33ad94a11a81` |

`GameTimer.h` and `GameTimer.cpp` port CTimer::Initialise, Update and
UpdateVariables from the gta_sa.exe 1.0 US disassembly (0x5617E0, 0x561B10,
0x5618D0, with _ftol2 at 0x821B40), with names from gta-reversed
`Timer.cpp`/`Timer.h` at the same revision. Unlike upstream, the non-clipped
millisecond counter truncates the float sum (losing precision past 2^24 ms),
as the executable does. The host supplies the timer value and ticks per
millisecond; suspend/resume, slow motion and the audio timer hooks are not
ported. `tests/timer_behavior.cpp` checks the clipping, floors and pause.

| File | SHA-256 |
| --- | --- |
| Timer.cpp | `bdcf3e6cc2896606c52bafe799a5ac574f7b6847a41ed61e74b2ddce9634a0d7` |
| Timer.h | `ec68f98895d3fbf51ed1ac8a414b18a262dc51dd962ec5c219df1d1c182744f6` |

`CullZones.h` and `CullZones.cpp` port CCullZones and the cull-only subset of
CFileLoader::LoadScene/LoadLine/LoadCullZone from the gta_sa.exe 1.0 US disassembly
(SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`): Init 0x72D6B0,
point containment 0x72D850, the queries 0x72D970/0x72D9F0/0x72DA70/0x72DAD0, the Add functions
0x72DB50/0x72DC10/0x72DF70, Update 0x72DEC0, LoadCullZone 0x5B4B40, LoadScene 0x5B8700, LoadLine
0x536F80 and _ftol 0x821B40. gta-reversed is a map of names only; no upstream code remains
(docs/notes/gta-reversed-provenance.ru.md). `tools/prepare_cullzones_exe_oracle.py` runs the
CCullZones functions in Unicorn and `tests/cullzones_exe_comparison.cpp` compares the stored
zones, every query and Update with the port.

The port owns growable lists instead of the 1300/40/72-entry arrays, injects
frame/camera/player/alive state, and returns a wanted-level-5-no-drop request
instead of calling CPed. IPL files append transactionally; malformed records
and non-finite file values are rejected rather than reproducing unchecked
scanf failures. The parser models binary-mode fgets chunks of 511 bytes,
control/comma normalization, section prefixes and the unused path-section
early exit. Only cull records are loaded; other IPL content is not ported.

Third-party material retains its upstream provenance; this document does
not relicense it. Unreal Engine is obtained separately under Epic's terms.
No original GTA assets or Unreal Engine source are included in this project.

`WorldRenderer.h` and `WorldRenderer.cpp` port CRenderer map-entity visibility
and LOD selection from the gta_sa.exe 1.0 US disassembly: SetupEntityVisibility
(0x554230), SetupMapEntityVisibility (0x553F60), SetupBigBuildingVisibility
(0x554650), AddEntityToRenderList (0x5534B0), ProcessLodRenderLists
(0x553770), the ms_lowLodDistScale part of ConstructRenderList (0x5556E0),
CVisibilityPlugins::CalculateFadingAtomicAlpha (0x732500),
CCamera::IsSphereVisible (0x420C40) with the frustum normals from 0x514D60,
the LOD distance multiplier from CCamera::Process (0x52C990) and the big
building rule from CFileLoader::LoadScene (0x5B5262). gta-reversed at the same
revision was the map of names and structure:

- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Renderer.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/VisibilityPlugins.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Entity/Entity.h

Where upstream differs from the executable the port follows the executable:
ProcessLodRenderLists repeats its second pass while an entry changes (upstream
`while (false)` never runs it), tests `m_NumLodChildren > 0` there instead of
the rendered count, and stores and tests 0x80 for "children cannot render"
(upstream sets -1 and tests 128, which an int8 never equals). The frustum
uses the stored half-angle factor 0x3C0EF921 (3.1415/360) and unnormalised
vertical normals scaled by the screen height/width. Buildings and dummies with
atomic models are handled; vehicles, clumps, glass, the first-person vehicle,
occlusion (COcclusion), the grass-house draw-last list and CStreaming requests
are not, and ScanWorld's sector polygons are replaced by visiting every entity
(normal entities first, then big buildings, as ScanWorld orders them).

`WaterLevel.h` and `WaterLevel.cpp` port water data, height queries, waves,
camera submersion and the water-fog envelope from the gta_sa.exe 1.0 US
disassembly. gta-reversed at revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` supplies names and structure:

- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/WaterLevel.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/WaterLevel.h
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Maths.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Camera.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Weather.cpp

Executable SHA-256:
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
Reviewed addresses: the parser inside WaterLevelInitialise 0x6EAE80
(records 0x6EAF80..0x6EB5EF); AddWaterLevelVertex 0x6E5A40;
triangle/quad addition 0x6E7D40/0x6E7EF0; block lists
0x6E5750/0x6E7B30; triangle/quad tests 0x6E5E90/0x6E5BB0;
GetWaterLevelNoWaves/GetWaterLevel 0x6E8580/0x6EB690;
AddWaveToResult 0x6E81E0; integer-coordinate waves 0x6E7210/0x6E6EF0;
sine table initialization 0x59AC90; normalization 0x59C910.
CCamera::Process writes UnderWaterness at 0x52CD3B/0x52CD66/0x52CD73
(fragment 0x52CC32..0x52CD83). CWeather::Update writes WaterFogFXControl
at 0x72C35C/0x72C36F/0x72C38E (fragment 0x72C2C9..0x72C398).

Differences from upstream follow the executable:

- Vertex coordinates on, as well as beyond, +/-3000 reset all render
  parameters to ocean defaults (z=0, bigWaves=1, smallWaves=0, flow=0).
  Upstream constrains only outside points and assigns all-zero parameters.
- The original quad parser copies the second vertex's flowY to the first
  (0x6EB491/0x6EB4F1). Upstream's replacement stream parser does not.
- The native parser skips lines beginning with ';', '*' or lowercase 'p',
  tries 29 then 28 quad fields, otherwise a triangle, and defaults flags to
  1. Upstream replaces this with a generic stream parser and default flags 0.
- Wave arithmetic uses the stored native constants, including sine step
  0x3CC90FDB and phase-index multiplier 0x4222F983. Upstream derives phases
  from its approximate PI=3.14159, divides to index its sine table, offsets
  the cosine in radians, and groups amplitude/normal/lighting operations
  differently. The port preserves native operation order and the wrapping
  NEG of INT_MIN. Its sine table uses float sin rather than x87 FSIN.

Several upstream functions (height queries, block construction, the smaller
wave routine and AddWaveToResult) are only executable-call wrappers. Those
were reconstructed from the executable, not validated against the wrappers.
Quads are split into two affine triangles; waves are interpolated on a
two-metre triangle grid. The native asymmetric null-wave-pointer behavior
of quad/triangle Z filtering and output changes on failed candidates are
preserved. Water height queries do not read CClock minutes. Timer milliseconds,
water time offset, Wavyness and SunGlare are explicit wave inputs.
UnderWaterness uses a probe 0.4 metres along the camera forward vector and
retains the previous camera-depth global when dry. WaterFogFXControl comes
from timecycle water-fog alpha and its previous envelope, not water geometry.

Owned vectors replace fixed-capacity arrays. Loading is transactional and
rejects malformed/non-finite records, unsupported polygon shapes and index
capacity overflow; the executable has no equivalent safe validation.
Direct additions require rebuilding blocks before queries. Texture/render,
flow-update and ground-collision/depth functions are not ported.

The optional oracle executes the hash-checked executable's original water,
wave, block, camera and fog instructions in Unicorn x86 with x87 precision
control set to 24 bits. Host file/scanf services are substituted and execution
stops before texture loading. It checks both local water files: all geometry,
flags and lists; 10,092 queries; 1,000 direct wave/shading cases; 360 camera
cases; and 1,000 fog cases. No-wave outputs match bit for bit. Wave-query
heights use 2e-5 absolute tolerance; other wave/camera floats use 2e-6, allowing
the float-sin/x87-FSIN difference. This does not run a full game process,
establish its runtime FPU control word or verify CRT parsing equivalence for
malformed numeric tokens. All generated geometry and oracle data stay in the
ignored build directory. No original assets or executable bytes are committed.

| File | SHA-256 |
| --- | --- |
| WaterLevel.cpp | `382208350c75aabde3c84dd725dccc7deecc96cca82dd15ad62ebc8c99936502` |
| WaterLevel.h | `9ebaa60891b5ac173fc39707cae1e554f9e37392714c1b0092286d103e7d3afb` |
| Maths.cpp | `97719a87c09224753cf4d9fbab9af5b025492ba0380553a9f1bbce75742f2b17` |
| Camera.cpp | `bf288196f8c432dc10d48e93325fdd6225ea4b243dade012162088096f185f2e` |

The aim camera and the free-aim crosshair (`Private/FollowCameraAimWeapon.cpp`, the aim parts of
`FollowCamera.*`, `Hud.cpp`'s DrawCrossHairs and `WeaponRadiusOnScreen` in `WeaponFire.cpp`) port
CCam::Process_AimWeapon (0x521500) and CHud::DrawCrossHairs (0x58E020), neither reversed upstream,
CCamera::HandleCameraMotionForDuckingDuringAim (0x50D090) and CPlayerPed::GetWeaponRadiusOnScreen
(0x609CD0) from the same disassembly; gta-reversed gave the names of the statics and fields:

| Source | SHA-256 |
| --- | --- |
| Cam.cpp | `2df8f5b892109c4f71173b09558877dbdc79ef0ec6cf3fb15bbfcce9962a214d` |
| Camera.h | `8c293033729017d6853f1ec240895b1266b64e986ebbf2152de02927be8992a2` |
| Hud.cpp | `56bd6d4a917290b1a385e3103c800b1991948a342b923213e19fab625458522d` |
| PlayerPedData.h | `f65775d2237827ae7f028e54e14cf648d3c8d6c1894af7f1a6d3d8e06d11ab82` |
| Scripts/TheScripts.h | `0752ee8199640597c0e4cebc5e1e6609948ed236773731cbeb715710cf9871fb` |

Bullet damage (`Public/{BulletImpact.h,VehicleDamage.h}`, `Private/{BulletImpact.cpp,VehicleDamage.cpp}`)
ports CWeapon::DoBulletImpact (0x73B550), CVehicle::InflictDamage (0x6D7C90),
CVehicle::CanVehicleBeDamaged (0x6D1280) and CPhysical::CanPhysicalBeDamaged (0x5448B0) from the
same disassembly; gta-reversed was the map of names and fields, no upstream code was copied:

| Source | SHA-256 |
| --- | --- |
| Weapon.cpp | `4aec40e808c686f554cf2d6f3328f2ab0d699a3d6b5e2a48a1917bf0542a845f` |
| Entity/Vehicle/Vehicle.cpp | `9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042` |
| Entity/Physical.cpp | `3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704` |
| Weather.cpp | `4260a7a8a92827e4fdd73cbb6c36741561ceaca8a4bc084c58e09018594b6266` |

`ColModel.h` and `ColModel.cpp` read collision files as CFileLoader::LoadCollisionFile
(0x538440, 0x5B5000) and LoadCollisionModel / Ver2 / Ver3 (0x537580, 0x537EE0,
0x537CE0) lay them out, using the ColHelpers record structures of gta-reversed at
the same revision as the map:

- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/FileLoader.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Collision/ColHelpers.h
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Collision/CollisionData.cpp

The game keeps the file bytes and points into them; the port copies each array
into owned vectors, counts vertices as the highest face index plus one (the file
stores no vertex count), and rejects records whose offsets leave the record.
Model lookup by name and id (CModelInfo, CColStore slots) stays with the caller.

`Collision.h` and `Collision.cpp` port the CCollision line tests from the gta_sa.exe
1.0 US disassembly: ProcessLineOfSight (0x417950), ProcessVerticalLine (0x417BF0),
ProcessLineSphere (0x412AA0), TestLineBox_DW (0x412C70), ProcessLineBox (0x413100) with
CalculateColPointInsideBox (0x411EC0), ProcessLineTriangle (0x4140F0),
CColTrianglePlane::Set (0x411660), Invert (0x59B920), the matrix-vector products
(0x59C890, 0x59C790) and CVector::Normalise (0x59C910). gta-reversed at the same
revision was the map:

- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Collision/Collision.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Collision/ColTrianglePlane.cpp

Where upstream differs from the executable the port follows the executable:
TestLineBox_DW builds Cohen-Sutherland outcodes from float sign bits and clips with a
reciprocal per axis (upstream tests the six planes directly); ProcessLineBox returns a
hit at t = 0 with the nearest face when the line starts strictly inside the box, and
computes each face as t = a / (a - b) from the start and end plane distances;
ProcessLineSphere sums the squared direction as (dz^2 + dx^2) + dy^2; the triangle
plane axis comes from the stored int16 normal; ProcessLineTriangle rejects only when
both ends are strictly on one side, uses different summation orders for the two ends
and tests the nearest distance after the inside test; ProcessVerticalLine transforms
the line with an inline transpose instead of Invert and keeps its end point. The port
drops the CalculateTrianglePlanes LRU cache (planes are kept per model) and takes the
see-through and shoot-through surface bits as an input.

tools/prepare_collision_oracle.py runs the original routines in Unicorn (x87 PC=24) on
the player's collision files; tests/collision_upstream_comparison.cpp matches all
24,000 line queries bit for bit (CMake options SA_COLLISION_EXE and SA_COLLISION_DIR).
Only generated fixtures are written, never executable bytes or game data.

`CollisionWorld.h` and `CollisionWorld.cpp` hold the CWorld sector grid for collision
queries: CEntity::GetBoundRect and CEntity::Add, CWorld::ProcessVerticalLine,
FindGroundZFor3DCoord and ProcessLineOfSight (0x56BA00) with its sector walk. The
sector index is floor(double(x * 0.02f + 60.0f)) as 0x56BA2F computes it, and a line
inside one row or column is walked from the origin's sector to the target's (upstream
walks from the larger index down). The oracle records the sectors the original passes
to ProcessLineOfSightSector; 4,000 random walks match. Only buildings are held: the
dummy, object, vehicle and ped lists, the camera-ignore check and weapon spread are not
ported.

`PathFind.h`, `PathFind.cpp`, `PathFindQueries.cpp` and `PathFindSearch.cpp`
port exterior path data and queries from the gta_sa.exe 1.0 US disassembly.
gta-reversed revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` supplies names and structure:

- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/PathFind.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/PathFind.h
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/NodeAddress.h

Executable SHA-256:
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
Reviewed entry points: LoadPathFindData 0x4529F0 (relocated body 0x156F750);
closest node/region/link distance 0x44F460/0x44F2C0/0x44F190, segment-square
distance 0x412850; nth node 0x44F8C0; node pair 0x44FEE0;
script coordinates 0x4505E0/0x450780; orientation 0x450320;
water nearby 0x450DE0; DoPathSearch 0x4515D0;
ComputeRoute 0x452760 (0x156B7D0); TestCoorsCloseness 0x452000;
road switches 0x452C80/0x452820/0x452F00, node propagation
0x452160 (0x15646A0), neighbour count 0x4504F0;
switch eligibility 0x44D3E0 (0x1561710);
mission cleanup 0x44D3B0 (0x156DE10);
dont-wander 0x450560/0x44D400; bridge lights 0x44D960;
adjacency/intersections 0x44D230/0x44D790/0x44D480; regions 0x44D830..0x44D930.

Where upstream differs, the executable is followed:

- IsWaterNodeNearby uses horizontal distance, including the square root,
  and a strict radius comparison (0x450E0B..0x450E5B). Upstream uses squared
  3D distance and an inclusive comparison.
- Two-node script placement uses the opposite perpendicular and normalizes
  a 3D temporary whose Z still contains the first node's height
  (0x4508B4..0x4508EE). Upstream uses a normalized 2D direction. Single-node
  placement uses the area's link array at baseLink (0x45064D..0x450660),
  rather than indexing the array of area pointers by baseLink as upstream does.
- Switch propagation compares a neighbour's current/original bits when
  restoring, and counts that neighbour's eligible neighbours
  (0x1564758..0x1564781). Upstream compares the requested flag and recounts
  the current node instead. Native road-cache removal retains the repeated
  copy-i+1-to-i bug and ignores vehicle/pedestrian type when pruning; the
  optional upstream stray-area correction is not adopted.
- Loader dynamic-link metadata initializes the current area's 16 entries
  in both arrays (0x156F9F5..0x156FA19). Upstream initializes rows 0..15 instead.
- DoPathSearch reconstruction uses baseLink, increments output count once,
  and stops at the target/capacity (0x4519FD..0x451B19). Upstream's draft
  reconstruction omits baseLink, double-increments count and has a different
  loop condition. Its source is marked unreversed. Closest/nth/pair,
  orientation and ComputeRoute are largely executable wrappers there.

The port preserves the native weighted nearest-node score, four expanding
region rings, flag filters and tie order; the zero-based nth query's marking;
pair heading toward the first node; native float constants, including
0x3AAEC33E (region scale), 0x3E99999A/0x3E4CCCCD (nearest weights), and
0x42652EE0 (heading conversion). Routing is reverse integer Dijkstra with
512 intrusive buckets, not A*: it retains the 32766 distance sentinel,
4950-visited limit, lane/water/forbidden-node tests, output truncation, empty
queue check before success and unchanged distance on expansion failure.
TestCoorsCloseness reverses the supplied points and aliases its output
distance with its incoming path-type stack slot; a budget failure can thus
report closeness. Mission switch cleanup retains the first 54 records.

All 64 exterior areas are resident, unlike the original position-based
streaming. Eight dynamic interior areas, dynamic-link mutation, streaming,
pedestrian wandering, spawn generation, save files and traffic simulation
are outside this port. Serialized x86 queue pointers are replaced by a local
indexed workspace. Bad counts/ranges, missing nodes and invalid addresses
are handled safely; original memory corruption and null-pointer crashes
are not reproduced. Heading uses float atan2 instead of x87 FPATAN.

The optional oracle executes the hash-checked original code in Unicorn
2.1.4, x87 PC=24, replacing allocation and stream reads. It skips only the
obfuscator's balanced PUSH SS/POP SS at 0xCB73F2; its stack/flags are unchanged
and the temporary stack memory is immediately overwritten by PUSHFD.
It verifies counts and FNV-1a checksums of all decoded arrays and dynamic
metadata in 64 local files, then 1,080 query/state operations, including
200 searches, 20 ComputeRoute and 50 closeness cases. Addresses, route nodes,
distances, flags and cache records agree exactly; coordinate/heading checks
use absolute tolerance 3e-5 for float normalization/atan2. The 4950-node limit
was also checked against original instructions on a synthetic chain.
No full game runtime, native FPU control-word trace, UE integration,
performance or Linux check is claimed. Generated fixtures, manifests and
game data remain outside Git. Third-party provenance is unchanged.

| File | SHA-256 |
| --- | --- |
| PathFind.cpp | `e56c09657f5247a4f1c5914e183a60c2def1d55c773bf488505837e71d4f5006` |
| PathFind.h | `357ab650168e37e361b942ed271e2221605b075899dc0a8f273b30c59dd6f331` |


`SurfaceInfos.h`, `SurfaceInfos.cpp`, `SurfaceInfosQueries.cpp`,
`HandlingData.h`, `HandlingData.cpp`, `HandlingNames.cpp` and
`HandlingConversions.cpp` port SurfaceInfos_c and cHandlingDataMgr data and
queries from the gta_sa.exe 1.0 US disassembly. `SurfaceHandlingText.*` owns
portable file parsing.
gta-reversed revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` supplies
names and structure; the executable is the behavioral reference, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.

Reviewed executable functions:

- Surface name mapping 0x55D220; adhesive table 0x55D0E0; surface records
  0x55EB90; audio records 0x55F2B0; getters 0x55E5C0..0x55EB30;
  pair adhesion 0x55EB50. There are 179 named materials. The owned array
  and collision filter conversion safely cover all 256 byte-sized IDs.
- Handling loader 0x5BD830..0x5BE47F; FindExactWord 0x6F4F30;
  GetHandlingId 0x6F4FD0; game/world units 0x6F5080/0x6F5010;
  bike game/world units 0x6F5290/0x6F5240; transmission ratios 0x6D0460;
  flying/boat pointer ranges 0x6F52D0/0x6F5300;
  front/rear drive 0x6A0480/0x6A04B0.
- Native conversion constant initialization 0x854350/0x854390 writes
  0x39D1B717 and 0x3BB60B6A. Bike radians use 0x3C8EFA35, world degrees
  0x42652EE0; animation initialization/copy use 0x5B9EB0/0x5B9E40,
  with group base 88. The original parsing service is LoadLine 0x536F80.

Where upstream differs, the executable is followed:

- Surface integer columns are truncated to bitfields, not converted to
  bool: 2 clears a one-bit field, and -1 sets it (0x55EFF2..0x55F27B;
  audio 0x55F314..0x55F3F6). Signed grip bytes retain the low eight bits
  after truncation, including negative wet grip (0x55EE16..0x55EE56).
- FindExactWord returns entryCount on a miss (0x6F4F70..0x6F4F86),
  rather than -1. It keeps the first prefix match. GetHandlingId compares
  at most 14 bytes and returns 210 on a miss (0x6F4FD0..0x6F5001),
  rather than upstream's full strcmp and unreachable assertion.
- Handling parsing uses strtok/atof/atoi (0x5BD830), not upstream's sscanf
  replacement. Numeric suffixes such as the flying record's `14s` remain
  accepted numeric prefixes; no extra character is consumed from the next
  token. ABS uses the full integer's truth value before byte storage
  (0x5BE308..0x5BE315). Hex model flags retain their low 32 bits, including
  the nine-digit value in the local handling file.
- Engine acceleration is multiplied by binary64 0.4 before its first
  float store (0x5BE2B2). The port scales decimal digits by 4/10 before
  float parsing. Equality is established for the tested data, not all
  possible halfway decimal tokens or all CRT error behavior.
- RCBANDIT and USE_MAXSP_LIMIT use the requested converted speed, not the
  drag-limited temporary (0x6F5161..0x6F519C). The speed-limit branch
  multiplies by 0x3F555555 instead of dividing by float 1.2. Drag uses
  ((drag/1000)*0.5)*speed*speed (0x6F513A..0x6F514B), unlike upstream's
  grouping. The decrement uses binary64 0.01 (0x6F50FD, operand at
  0x85A308), so replacing it with float 0.01 changes low-speed results.
  A local integer implementation rounds that subtraction to binary32
  without double arithmetic; the remaining physics arithmetic is float.
- Gear initialization multiplies by the stored rounded reciprocal gear
  count (0x6D0483..0x6D04DA), unlike upstream's division per expression.
  Native flag order and float constants are retained. Bike angles use
  native constants, with float sin/asin in place of x87/CRT transcendental
  evaluation. Animation flag inputs are tested for nonzero before their
  power-of-two contribution (0x5BDD31..0x5BE070).

The original loader directly stores boat and flying fields; it calls no
additional ConvertBoatDataToGameUnits or flying-unit conversion routine
(0x5BDA44..0x5BDB8B, 0x5BDBD4..0x5BDCBD). No invented conversion is applied.
Vehicle model/handling flags remain raw uint32 values, including unknown
bits. Animation timings and flags are data only; animation playback,
vehicle dynamics and drive acceleration are not implemented here.

Loading uses explicit file bytes and owned arrays, with transactional
failure on malformed, non-finite or unsupported records. Missing names,
invalid indexes, bad counts and six forward gears cannot corrupt memory.
Empty handling lines are skipped instead of reusing stale native pointers.
Seven-row adhesive-table overflow and native out-of-range reads are not
reproduced. Unknown surface names still alias DEFAULT. Surface info/audio
reloads preserve unspecified fields and unknown categorical values.

The optional executable oracles execute unchanged gameplay and Hoodlum
instructions in Unicorn 2.1.4, x87 PC=24. Host file, strtok, atof, atoi and
scanf services are substituted. No protected jump stubs are bypassed.
Manifests record executable, source, input and fixture SHA-256 values.
All generated fixtures and data snapshots remain ignored. Exact CRT
handling of every malformed/overflow token, a full original process and
its runtime FPU control word, UE integration, Linux and performance have
not been verified. Source provenance is unchanged; no game assets are shipped.

Upstream sources: https://github.com/gta-reversed/gta-reversed/tree/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa

| File | SHA-256 |
| --- | --- |
| SurfaceInfos_c.cpp | `30387a4b7f8617e667ca06e0b8bb289fa47ab588f4dcf0aae2bb923791d8c785` |
| SurfaceInfos_c.h | `8cdb13c3fe037873934f042e18dceaa747d2b322495f83aae0f40fbfc8b234cd` |
| SurfaceInfo_c.h | `725c90fdea84a77fb830b656a1374374a70f6d791cad065dad9531f331d320de` |
| Enums/eSurfaceType.h | `de02d948d327b524fa9f1315674ec47dfc3f95960de35babe8693291055f88b1` |
| cHandlingDataMgr.cpp | `bb16a0d3068d4097ec97de44d457e089e4cec36ac62bab5fe9559b8f73643474` |
| cHandlingDataMgr.h | `a884fbd43e07fccff9812824d123ee35d1050e6902fcc6a559824dded809e31d` |
| cTransmission.cpp | `ab3049d8bfb1749b0481b8ddbf320e7817909a379d3d0fc7b5f1a3cdf952fa68` |
| cTransmission.h | `9f210249131d23cce10edfa130c04453fc812b2924cddf8c2dddf59e4539b5ab` |
| tHandlingData.h | `ea37455813b823f871ec95d5d9a796246b66e91be7241a2858caf7731ad08105` |
| tBikeHandlingData.h | `3dc9f6086dbe54afac6092a90baf4d882671300057111fbe75066926cfb415d8` |
| tFlyingHandlingData.h | `c9a07bcd69c7f8ca8b32c6f4407a1302c8f53d195cba0f73c4927e1406609559` |
| tBoatHandlingData.h | `2b5c73cbc4516ec0d702ef11d61e083200177f25afadc47f3d3978da5181d5ea` |
| VehicleAnimGroupData.cpp | `837cd1598ce22d4fe6051820c97ec8b408a5cf79a4af1dede38a3fb33f3c3e3a` |
| VehicleAnimGroupData.h | `63f5c5c3f6e38e99cd5113afcd7557e7ee82a3654e31b03118ed50efc79e8915` |

Validation: 3,642 surface and 1,537 handling oracle operations passed.
All fields compare bit for bit except bike sine (absolute 1.2e-7) and
world asin/degree results (4e-6). The full configured CTest suite passed
23/23 in Release x64 MSVC 19.44; 39/39 compiling semantic mutations were
caught and restored. Both ordinary tests also passed in a fresh build
without executable/data inputs. Wrong executable and source hashes were
rejected. These checks do not establish full game/runtime compatibility.

CollisionWorld's sector registration follows CEntity::GetBoundRect (0x534120) and
CEntity::Add (0x5347D0) in the executable: the right edge is clamped to 2999 at >= 3000
but the top edge only above 3000 (upstream clamps both at >= 3000), and the unclamped
sector range is walked with each index clamped as the entity is added. Buildings without
a matrix (CSimpleTransform, 0x54ECE0) are not modelled: the port always transforms the
box corners with the entity matrix.

TheZones.h, TheZones.cpp, TheZonesQueries.cpp, TheZonesState.cpp, PedStats.h,
PedStats.cpp and PedStatsTypes.cpp port CTheZones, CPedStats and CPedType data
and queries from the reviewed gta_sa.exe 1.0 US image. gta-reversed revision
afbc26d70675b9138b740b857ffdcaeaa7c5ca7c supplies names and structure.
Executable SHA-256:
237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059.

Reviewed executable entry points:

- Zones: Init 0x572670, population/reveal reset 0x5720D0/0x572110,
  visited query 0x572130, info assignment 0x572180, containment 0x572220,
  point test 0x572270, level 0x572300, smallest zone 0x572360,
  zone info 0x572400, gang colours 0x572440, navigation/map access
  0x572590/0x5725A0, distance 0x5725B0, reveal 0x572800,
  creation 0x5728A0, FindZone 0x572B80, label lookup 0x572C40,
  radar setter 0x572CC0, timed update 0x572D10.
- IPL: LoadScene 0x5B8700, zone dispatch 0x5B894B, LoadZone 0x5B4AB0.
- Ped stats: initialization 0x5BF9D0, loader 0x5BB890,
  stat lookup 0x6088D0, info lookup 0x608860, indexed access 0x5DE7C0.
- Ped types: initialization 0x608E40, loader 0x608B30, name 0x608790,
  bit 0x608830, row/mask getters 0x6089B0/0x6089D0, relationship set
  0x608E20, clear mask/category 0x6089F0/0x608A20, police query 0x608A40;
  CAcquaintance operations 0x608960..0x6089A0 and 0x608DA0.

Where upstream differs, the executable takes precedence:

- SetZoneRadarColours preserves alpha (0x572CDB..0x572CFD); upstream sets
  255. Zero gang density produces alpha 0, not 55 (0x57251A..0x57253D).
  Nonzero alpha is clamped as an integer to 55..120 before byte narrowing.
- Population reset preserves RGBA and upper race bits, resetting gangs,
  dealer and first flags byte to 5 (0x5720E0..0x572104). Upstream replaces
  the entire structure with defaults.
- Update writes the timestamp after revealing (0x572D54..0x572D65), unlike
  upstream. The strict >5000 ms threshold and unsigned wrapping remain.
  Init does not reset the update function's static timer state.
- Visited indexing uses float 0x3ADA740E, byte-narrowed coordinates and
  10*x-y+9 (0x572130..0x572173, 0x572849..0x57288F), rather than division
  and optional clamping in upstream. Final out-of-range indexes are safe.
- CreateZone sorts float endpoints before int16 conversion
  (0x5728A0..0x572900). Info assignment precedes the count increment
  (0x572B3F..0x572B4A); the port reuses the first earlier identical label.
- GetPedStatInfo returns the matching record, not the first unequal one
  (0x6088A9..0x6088BB). Shooting rate occupies the uint16 flags field
  (0x5BB9AB..0x5BB9C5), rather than an independent extra column.
- GetPedFlag uses a signed guard and masked shifts for negative IDs
  (0x608834..0x608840); upstream rejects them. FindPedType returns 32 on
  failure. LoadPedData initially selects 32 (0x608B40), not MISSION8;
  an unsafe relationship source is rejected instead of corrupting memory.

Owned arrays retain capacities of 380 navigation/infos, 39 map zones,
43 stats and 32 ped types. Duplicate info labels share population state.
Smallest-zone selection uses XY perimeter and first-match ties. Labels
are copied/uppercased/truncated to seven bytes; lookup remains case sensitive.
Acquaintance setters retain the any-overlap early return, then otherwise
clear the mask from other categories. File categories replace prior masks.
Ignore is an API/storage slot, not a keyword recognized by the file loader.

File loading is transactional; malformed/non-finite input, overlong stat
names, capacity overflow and unsafe indexes fail safely. Owned stat names
and padding start zero instead of depending on allocator contents. Reload
preserves untouched rows and bytes after a shorter name's terminator.
Population convenience setters write the native bitfield layout; population
cycle group generation and script opcode dispatch are outside this port.

Oracles execute original instructions, including Hoodlum, in Unicorn 2.1.4
with x87 PC=24 and a mapped zero page for fs:[0]. Host file/CRT/allocation,
player coordinates and gang-war eligibility are injected; decision-maker
resource loading is excluded. Allocated oracle memory starts zero.
LoadScene stops at 0x5B8A25 after parsing and before world-object linking.
No protected entry points are bypassed. Source/exe/data/fixture hashes are
recorded; generated fixtures and original assets are never committed.

Full game runtime/FPU state, Unreal, Linux, performance, saves, GXT,
population scheduling, gang wars and ped physics/AI are not verified.
The discovery grid is separate from scripted city-access restrictions.

Validation: 16,761 zone and 2,477 ped oracle operations matched bit for bit,
including all loaded records and state transitions, with no float tolerance.
All 28 configured CTests passed in Release x64 MSVC 19.44. All 41 compiling
semantic mutations were caught and restored. A fresh build without oracle
inputs passed both ordinary tests. Wrong exe and source hashes were rejected.

Upstream: https://github.com/gta-reversed/gta-reversed/tree/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa


| File | SHA-256 |
| --- | --- |
| TheZones.cpp | `17ea5036ca6b53ee330380077828c81c4b94270f09fa8c9de0074318977c9e8b` |
| TheZones.h | `3a71e0986ca8890ba1a42d975d971d02dbf6cfe381bccb7a37ccc30308e273f6` |
| Zone.h | `6e68b4a81ee271b97e3ed2b1ce9a6fcc1ff87dd54ab7790cb908fb14c5624d93` |
| ZoneInfo.h | `a862e582eb7c5cc77091244adb9da1b028db8d7b9ce63a65f3088fba48eb13b4` |
| FileLoader.cpp | `68e06bff37bf42e6c51a681e79179411894ec0ce61f852966a2bb2676e22db46` |
| Scripts/Commands/ZoneCommands.cpp | `e748e393bd1a5dcd4ecc53484a7ca0e42782872bff5b22bb2552ddab64a8e564` |
| PedStats.cpp | `316086d716cc85f125b0553b32e7238f7aa22de251e42120f5d147313d4f6831` |
| PedStats.h | `ca105a64fd965faeedb580a2fa6f5e6ca9ea0517f432201790e5a98c5acbd0a0` |
| PedType.cpp | `58517d3ce7524341a0194d4dfc83f22a1ac99c45fb83d46204735d3df7cfe1d1` |
| PedType.h | `9d6edca5d4da52e55e246c9ece7110179af658c1a24f954f21e2a8fa13317f68` |
| Acquaintance.cpp | `c2cc53aadd7ca3ca10047c0e314bfcefec964eee7aced1eef1c2cc1db0a1cf20` |
| Acquaintance.h | `ecb21449b54576f6faf5d7b64959d4a4354c308187afc764c591e059736caf2c` |
| Enums/ePedType.h | `0660ac410e926ed66ff4cc5cb1abdeeb65057f465eab6efa2db27f66d1980947` |
| Enums/ePedStats.h | `23c920410baa435805e913cde2447b67320ed9a9ad981e43b30b2df4e85fb1d0` |

## Population cycle and population model groups

`PopCycle.*`, `PopulationGroups.*` and their private split files port the
CPopCycle/CPopulation/CCarCtrl/CGangs/CLoadedCarGroup data and selection functions from the
gta_sa.exe 1.0 US disassembly. gta-reversed, revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`,
served as the map of names and interfaces only: tools/upstream_similarity.py finds no shared code
(at most 34 tokens, the executable's own tables), and the popcycle and population oracles check
the port against the executable (docs/notes/gta-reversed-provenance.ru.md). Relevant upstream
sources:

- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/PopCycle.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Population.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/CarCtrl.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Gangs.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/LoadedCarGroup.cpp
- https://github.com/gta-reversed/gta-reversed/blob/afbc26d70675b9138b740b857ffdcaeaa7c5ca7c/source/game_sa/Streaming.cpp

No new license is assigned to third-party material. PopulationText
and the tests/oracle drivers are portable support code for this extraction.
Game data is supplied by the user and is never redistributed.

Behavior is checked against the user's reviewed gta_sa.exe 1.0 US:
SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
Production code contains no fixed-address game globals or x86 instructions.
The 33 x 3 translation table (0x8D2540), default police model IDs
(0x8A5A8C/0x8A5AA0) and dealer growth chances (0x8D24F0) are algorithm
metadata, not copied data-file fixtures.

Reviewed executable entries:

| Purpose | Address |
| --- | --- |
| Popcycle initialise/load | 0x5BC090 |
| Full update / percentages / dealer growth / dodgyness / gang area | 0x610BF0 / 0x610770 / 0x6104B0 / 0x610560 / 0x6106D0 |
| Rain-adjusted other-ped percentage / ordinary group / gang choice | 0x610310 / 0x610420 / 0x60F8D0 |
| Appropriateness / group membership / race acceptability / dealer kill | 0x610150 / 0x610210 / 0x610720 / 0x610490 |
| New pedestrian type / car model category | 0x60FBD0 / 0x424CE0 |
| Ped/car group loaders | 0x5BCFE0 / 0x5BD1A0 |
| Civilian / gang / police occupation | 0x612F90 / 0x611550 -> 0x5DE5A0 / 0x610F40 |
| Compatible stats / sunbather | 0x610F50 / 0x611760 |
| Car to load / police car / default cop car | 0x421900 / 0x421980 / 0x407C50 |
| Loaded car weighted choice / least-used choice | 0x611C50 / 0x611E90 |
| Gang sequence init / element (protected targets) | 0x421740 -> 0x15616E0 / 0x421770 -> 0x1565130 |

Executable behavior retained where the pinned upstream differs:

- 0x5BC383..0x5BC47A always rescales all 18 byte weights using float
  division/multiplication and truncation, then adds the remainder to the
  **last** greatest normalized weight. Upstream rescales only sums below
  100 using integer math, or disables normalization under FIX_BUGS.
- 0x5BC4EC..0x5BC4FB clears time/week/current-info and sets zone type -1
  after loading. The refactored upstream initializer omits these stores.
- 0x610785..0x6107AE caps the dealer fraction with **min(0.1, d*0.01)**;
  upstream uses max. 0x610905..0x610978 uses (cop+gang)+dealer for the
  normalization sum and ((1-dealer)-gang)-cop for the remaining fraction.
  Float multiplication/order is preserved instead of upstream's division
  and regrouping. 0x610A60..0x610A65 uses **max(20, base)** during riots,
  whereas upstream uses min. 0x610310..0x6103C7 returns an **integer**
  rain-adjusted percentage in EAX, not upstream's float return type.
- 0x6104B0 updates dealers only across a minute boundary, traverses the
  used zone-info count, compares rand()*float(1/32767) against the chance,
  and consumes a random value even at the strength cap. Upstream reverses
  the minute guard, checks map count/traverses full capacity, and compares
  the raw integer random value against a float chance. 0x610560 accumulates
  each gang's float contribution separately rather than summing then dividing.
- 0x610150 scans 18 groups and tests each weight value; upstream scans 33
  groups and accidentally tests an array pointer. 0x60F8DC..0x60F908 selects
  only eight gangs under the streets cheat. Normal gang selection returns
  0 when densities sum to zero and uses reciprocals/strict score increases.
- 0x60FBD0 preserves native dealer/gang/cop/civilian tie priority, the last
  loaded dealer, and zero-density gang failure. Unlike upstream, an early
  failure does not proactively reset the caller's model output. The portable
  result starts with type/model -1; later failed attempts retain their writes.
- 0x612F90..0x613178 nests reference counts outside all eight loaded slots.
  There are 3 passes (5 in interiors with budget >20), or 7 when the test
  flag is false. Upstream walks 3/5/7 slots once and reverses that flag.
  The native attractor branch also consults 0x6110E0; upstream ignores its
  script-name argument. Its result is an explicit host metadata input here.
- 0x610F50 checks **both** stats against exclusions and has an asymmetric
  old-person restriction. Upstream returns from inside its first-stat loop.
- 0x1561700..0x1561705 uses bit **4** of the second random value for the
  gang sequence direction. Upstream uses (rand()/4)%2 (bit 2).
- 0x611CF3..0x611D14 weights only the actual loaded car count in the
  unfiltered branch; upstream's non-FIX_BUGS branch traverses all 23 slots.
  0x611EED..0x611EFA reads times-used as a **signed byte**. Both weighted
  group choices retain native inclusive boundaries, including zero-weight
  first-candidate bias. Gang car cheat selection at 0x424EFA uses range
  [0,9), distinct from the pedestrian cheat's eight choices.
- 0x5BD10E..0x5BD122 and 0x5BD2D2..0x5BD2E2 count attempted tokens, not
  resolved models, toward the 21/23 token limit. The pedestrian loader
  advances after an unresolved non-comment row; the car loader does not.
  Upstream's shared LoadGroup checks resolved-model count in both cases.

The ignored return value from 0x614490 (CCarCtrl::ChooseGangCarModel at
0x421A40 aliases CPopulation::PickGangCar) still consumes the weighted
loaded-gang-car draw. Both its failure and random consumption are retained
before the separate 23-slot gang-table selection at 0x424F28. This is
executed unmodified in the oracle, not substituted by an availability flag.

Both executable oracles execute original/Hoodlum instructions with x87
PC=24. The null page is mapped for fs:[0]. File/CRT text services, model
name lookup, player position, zone lookup, script suppression/blocking,
streaming availability, wanted flags, riots/mission/frenzy and attractor
eligibility are host inputs. rand() is substituted by the same explicit
MSVCRT generator used by the core. Compared popcycle/group-selection
entries, including protected targets, execute unmodified; injected
predicates are listed above. Popcycle zone lookup is isolated; spatial
lookup itself was tested by the earlier TheZones oracle. Synthetic model IDs deliberately exercise
the supplied mapping instead of assuming original IDE storage.

Malformed input, excess group rows, invalid indices, zero weight sums,
zero-sized gang sequences and invalid model registry keys fail safely.
Group loads are transactional and retain later rows on partial reload;
unused never-loaded rows start empty. For supported inputs the native
byte widths, padding sentinel 2000, token limits (21/23), unknown-token
counting and distinct ped/car empty-row behavior are preserved. The native
loaders' stack overruns, uninitialized memory and missing-final-newline
behavior are not reproduced. Registry keys must remain stable after load;
mutable metadata changes must preserve nonnegative frequencies.

This is data/query/selection code, not a spawning or streaming system.
The host supplies loaded slots, reference counts, model classification,
script attractor eligibility, wanted conditions, current world zone and
loaded gang-car pools. Vehicle/ped construction, population counters,
streaming requests, loaded-group maintenance, PickPedMIToStreamInForCurrentZone,
couple selection, attractor script parsing, special cheats changing groups,
AI/physics and full campaign integration are not ported or claimed tested.
UE compilation/runtime, native Linux runtime and performance are untested.
Fixtures and per-run identity manifests remain in ignored build folders.
The optional oracles pin the following upstream source SHA-256 values:

| Source | SHA-256 |
| --- | --- |
| PopCycle.cpp | `7b5bc336e600d2157147bfd1247ec21776bc319134a8ddf5712832933f6baf6b` |
| PopCycle.h | `5fd882e072af687a9c5690c3a803c0debb07ab63eeeb3aecab1e7a78a1aa9cf0` |
| Population.cpp | `3b139d2c23810d3356dee85626f0700b1ce431b24729e9ec0d91e1b9cd133383` |

## Ambient cars and ped zone slots (P7)

`Source/SaGameCore/{Public,Private}/CarCtrl.*`, `PedStreaming` in `Population.*` and
`Source/SaUnreal/Private/SaBootstrapTraffic.cpp` port CCarCtrl's ambient car creation and
removal distances and CStreaming's ped zone slots. The gta_sa.exe 1.0 US disassembly (SHA-256
`237dcd1b…e059`) was read directly for the head of CCarCtrl::GenerateOneRandomCar (0x430050),
GenerateCarCreationCoors2 (0x424210), CPathFind::Find2NodesForCarCreation (0x452090 -> 0x156D150),
the node search at 0x44FA30, ThisNodeWillLeadIntoADeadEnd (0x44D310 -> 0x1569F30),
CCarPathLink::OneWayLaneOffset (0x44DB00) and PossiblyRemoveVehicle (0x424F80); gta-reversed
revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` was the map of names and, for
GenerateRandomCars, StreamOneNewCar, StreamZoneModels, PickPedMIToStreamInForCurrentZone and
LoadVehicleObject, of their control flow. No upstream code was copied verbatim. Details and divergences: docs/notes/streaming.ru.md.

| Source | SHA-256 |
| --- | --- |
| CarCtrl.cpp | `1a0aef54451e4fbd48a21500d1a8c89e8d2fae89492a01d6ff3dcf358e3886dc` |
| CarCtrl.h | `86b87ecba1290da82af8ed81d34e3528925e25fade3ffd961483e679f3391d6b` |
| PathFind.cpp | `e56c09657f5247a4f1c5914e183a60c2def1d55c773bf488505837e71d4f5006` |
| PopCycle.cpp | `7b5bc336e600d2157147bfd1247ec21776bc319134a8ddf5712832933f6baf6b` |
| Streaming.cpp | `1046cb54fff2a5d863a12951b2d16b04c619a388b703a90213e3752d78b391f0` |
| FileLoader.cpp | `68e06bff37bf42e6c51a681e79179411894ec0ce61f852966a2bb2676e22db46` |
| Population.h | `49a7b66162734ff4480da6f02bfa09b2c7b34034a4b27382258bf301e482a711` |
| CarCtrl.cpp | `1a0aef54451e4fbd48a21500d1a8c89e8d2fae89492a01d6ff3dcf358e3886dc` |
| CarCtrl.h | `86b87ecba1290da82af8ed81d34e3528925e25fade3ffd961483e679f3391d6b` |
| Gangs.cpp | `07f9b56a3ba8ce00bd3cd1c4e5b022677703093d8013ce7a89777918f969d9e2` |
| Gangs.h | `5f939febb249c65e131294bc6dbedf007a21d524906e338a0dd57a2ddb004f04` |
| LoadedCarGroup.cpp | `c802c72108016673059d3b23b505dd58b4068e2828c913ea17c6366f5e1bc30b` |
| LoadedCarGroup.h | `24e071d5e5f393f5bb2db30354e7f508086a5208dedfcb70c209721a0bb04369` |
| Streaming.cpp | `1046cb54fff2a5d863a12951b2d16b04c619a388b703a90213e3752d78b391f0` |
| Models/PedModelInfo.h | `067ba71d45675beeaecbb8c6c9b449cdd13b421f1fff4c38bf8bee1eed42afde` |
| Models/VehicleModelInfo.h | `f2a69806c67e6041a22aabbc1da1fc631172ab8781a01e81a8a64daea392be9f` |

## HUD help box

HelpBox reconstructs CHud::SetHelpMessage (0x588BE0), StatUpdate (0x588D40),
WithNumber (0x588E30) and DrawHelpText (0x58B6E0) from the reviewed 1.0 US
executable, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
CFont was rewritten from the executable under its own oracle (ADR 0144).
No third-party code is assigned a new license. No game
assets or generated fixtures are distributed.

gta-reversed revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` supplied names
and addresses; DrawHelpText there is a native-call stub. Reviewed source
hashes, executable oracle boundaries and explicit host differences are listed
in `docs/notes/help-box.ru.md` and pinned in `tools/prepare_help_box_oracle.py`.
| Enums/ePedStats.h | `23c920410baa435805e913cde2447b67320ed9a9ad981e43b30b2df4e85fb1d0` |
| Enums/ePedRace.h | `df2352e4c6157b34161399ebccd21d921aefd6027c84f1fed071b0224c385cd9` |
| Enums/ePedType.h | `0660ac410e926ed66ff4cc5cb1abdeeb65057f465eab6efa2db27f66d1980947` |
| Enums/eModelID.h | `6f5398454b1f5507f0086e9bed7462f24837af58077379df5536cd00a0ad38b5` |
| ZoneInfo.h | `a862e582eb7c5cc77091244adb9da1b028db8d7b9ce63a65f3088fba48eb13b4` |

## Player control (PlayerControl.*)

`Source/SaGameCore/{Public/PlayerControl.h,Private/PlayerControl.cpp,
Private/PlayerControlMoveAnim.cpp}` port the on-foot player control from the
gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`). gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used only as a map of names,
structure offsets and enums; no upstream code was copied.
Divergences of upstream from the executable, by address:

- `CPad::JumpJustDown`/`GetJump` (0x540770, 0x540750) test the byte at
  `+0x11E`; upstream names it the duck-disable flag (`bDisablePlayerDuck`,
  which is `+0x11A` and used by `DuckJustDown` 0x540720).
- `CGeneral::GetRadianAngleBetweenPoints` (0x53CBE0) computes `pi - a` as
  `(pi/2 - a) + pi/2` (and similar pairs) with two single-precision roundings;
  upstream writes one subtraction from `PI`.
- `CPlayerPed::ControlButtonSprint` (0x60A610), `SetRealMoveAnim` (0x60A9C0)
  and `CPed::CalculateNewVelocity` (0x5E4C50) are not reversed upstream (they
  call the original); the port follows the executable. Upstream's
  `GetButtonSprintResults` body (behind an early original call) matches 0x60A820.
- `CStats::GetFatAndMuscleModifier(STAT_MOD_TIME_CAN_RUN)` (0x559AF0, case 7) is
  `stamina * 0.001 * 3000 + 150`, with 3000 read from the global 0x8CDE80.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Pad.cpp | `d8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9` |
| Pad.h | `b64bb8e59b9ae0e727703a8652dfa9e3a6a5bcccf47ac3dc3195829b10e255c4` |
| ControllerState.h | `98f2aacccd672d6adeb2630c0f89591ea9290341b7eb5f5041dbec76c422c75f` |
| Tasks/TaskTypes/TaskSimplePlayerOnFoot.cpp | `4d6f0bd036574db475b19837ba89a2bf45fcf4238a74215e6357eba88067ab86` |
| Entity/Ped/PlayerPed.cpp | `42dd0c79c9e0fdba06696a33f7bac9737285c42f3c6342d73d7088f4b652436b` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |
| Entity/Ped/Ped.h | `0b2225d814ece076babd3a34e08cf72070b9cdf7137c52fb2f1116faa441d339` |
| PlayerPedData.h | `f65775d2237827ae7f028e54e14cf648d3c8d6c1894af7f1a6d3d8e06d11ab82` |
| General.cpp | `8df39e2d61fd4ebd549013bf3efd4b5b84c824b7497cef5b94e2546411e99524` |
| Animation/AnimBlendAssociation.h | `4a8633b0a0e90bdb100ff27fe23bddcc62cb38c638faaab5db21e92230fa5dd3` |
| Enums/AnimationEnums.h | `050232f3cbef01f3308b3070bdd363a8664926a520a3e7827b18a8677b22231d` |

## Ped animation playback (CAnimBlend*)

`AnimBlendHierarchy.*`, `AnimBlendNode.cpp`, `AnimBlendAssociation.cpp` and
`AnimBlendClump.*` port CAnimBlendSequence/Hierarchy (uncompression, quaternion
flips, total time), CAnimBlendNode, CAnimBlendAssociation and the skinned paths of
RpAnimBlendClumpUpdateAnimations from the reviewed gta_sa.exe 1.0 US disassembly.
gta-reversed revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` served only as a
map of names, structure layouts and addresses. Where the executable
and gta-reversed differ, the port follows the executable:

- 0x4D1902 / 0x4D1C41: the end translation of a looping node is added when that
  node looped in this update, not when any earlier node did; the 3D callback adds
  the end translation (gta-reversed adds the current one).
- 0x4D35F3: the synchronised time step is `total / sumTime * sumBlend * step`;
  UpdateTimeStep (0x4D13A0) is not called by the update.
- 0x4D00E0 / 0x822380: acos keeps 24-bit precision for `(1 + x)(1 - x)` and its
  square root; FSIN takes the unrounded angle.
- 0x4D2DD5: `t = (1 - blendT) * BonePos + nextT * blendT`, rounded in that order.

`ShoulderBoneMatrix` ports CPed::ShoulderBoneRotation (0x5DF560) from the executable's
instructions: CMatrix::Invert (0x59BDD0 -> 0x59B920) and operator* (0x59BE30) through the
collision port's `Invert` and `Multiply`, and the 0x15 case of ConvertToEulerAngles (0x59A840) and
ConvertFromEulerAngles (0x59AA40). It is no longer adapted from gta-reversed; it is checked
bit for bit by `tools/prepare_shoulder_bone_oracle.py` (tests/shoulder_bone_comparison.cpp).

`BuildPackageSequence` and `CompressedSteps` follow the Resource System loader rules
of format sections 12.2-12.4 (`sa-resource-system` `src/anim/library.cpp`,
`channel_keys.cpp`, `key_rules.cpp`, `anp3_writer.cpp`; the same author's project).
No game data, executable bytes or derived fixtures are committed. The optional
oracle (`tools/prepare_anim_oracle.py`, `tools/anim_oracle.py`) pins these upstream
source SHA-256 values:

| Source | SHA-256 |
| --- | --- |
| Animation/AnimBlendNode.cpp | `99881cea9d205e11dc0064b708828f808d168d7276741f35266f7c9d43e232b4` |
| Animation/AnimBlendNode.h | `198c97c1a12debdb6008ec9e43e3f5b0eccf71d2c8ef8d6766bbe08664a12002` |
| Animation/AnimBlendAssociation.cpp | `1ba304eb81f40c4da0b7cb4a2c86fac6e790c90c4dbb514bd83ba6c9c1a855f8` |
| Animation/AnimBlendAssociation.h | `4a8633b0a0e90bdb100ff27fe23bddcc62cb38c638faaab5db21e92230fa5dd3` |
| Animation/AnimBlendSequence.cpp | `c9dcc64de49a3d71aec5248c4924a0311c7c4286f031908bbee7430e7eeb110e` |
| Animation/AnimBlendSequence.h | `97e6a52ac0afefc4d92f34f2bd84db1b30e29c8fd8289a14731e9097503a6a87` |
| Animation/AnimBlendHierarchy.cpp | `7483756c760ce38da67edbf2a2f34b14b11c4e3ddb2a8c68aaa3f270759788cb` |
| Animation/AnimBlendHierarchy.h | `537176b7fde55c1a7d97c208455390da38b2a2a1ac645825a7a3827c29b81533` |
| Animation/AnimBlendClumpData.cpp | `0878c1a6d309cdd9bd98099048132d8f09764e2dcf2a5a1d98b685ac4402a1a4` |
| Animation/AnimBlendClumpData.h | `8dee29bb7fa199025c17edcc87e4daee62f0c9d0cca9cbe4b61b2ba0bf1dbe5f` |
| Animation/AnimBlendFrameData.h | `11d397bf3cc46ed6e7b0bf983ade46fd9eefcda700d3d0440d42497f0288cdb4` |
| Animation/AnimSequenceFrames.h | `d4e1adaab0ab2317e929d8996f10537601aba80f1fc13998d2b940c99c2d38cf` |
| Plugins/RpAnimBlendPlugin/RpAnimBlend.cpp | `55f255359b0ac7fbae9b4a3104b858f1a466a8f8cfe12f82ed7d5a9da2bc3379` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |
| Core/Matrix.cpp | `cb477ccbd90bedced1d1383a04b4381280d8bbc7ad4148c9d194e5f0ea233ebf` |
| Core/Matrix.h | `c0990ad82f5b8e4e319bac7ff30a508e163f21a16c8da0c2241c87006da46cd1` |

## CWorld line, vertical-line and sphere queries

`CollisionWorldQueries.cpp` (declared in `CollisionWorld.h`) and `CollisionTests.cpp`
port from the gta_sa.exe 1.0 US disassembly CWorld::ProcessLineOfSight with its
Sector/SectorList (0x56BA00, 0x56B5E0, 0x566EE0), GetIsLineOfSightClear (0x56A490,
0x568AD0, 0x564970), ProcessVerticalLine (0x5674E0, 0x564500, 0x5632B0),
ProcessVerticalLine_FillGlobeColPoints (0x567620, 0x564420, 0x5636A0),
FindGroundZForCoord (0x569660), FindRoofZFor3DCoord (0x569750), TestSphereAgainstWorld
(0x569E20, 0x566140), CameraToIgnoreThisObject (0x563F40), CEntity::Add for dummies
(0x5347D0), CPhysical::Add (0x544A30) and CCollision::TestLineSphere (0x417470),
TestLineTriangle (0x413AC0) and TestLineOfSight (0x417730). gta-reversed at revision
afbc26d70675b9138b740b857ffdcaeaa7c5ca7c was the map:

| Source | SHA-256 |
| --- | --- |
| World.cpp | `ab5e2bf168f2045a893b7a376de366619f50765f8bc86b2d076db4c2b2a631b8` |
| World.h | `09e6e9e8bdcc279df04d2ad5ec005c8edc96be327eecea39bb9149e2400d94af` |
| Collision/Collision.cpp | `58e0e6660488082d1c01824a7d501f5ec1cb3db487c9efe6db6b4147ad803890` |
| Entity/Physical.cpp | `3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704` |
| Entity/Entity.cpp | `2ab067e3a0dde6a802adce114e573bf38aca68b8bfcf3af21be8ca84b9da1c25` |

Where upstream differs the port follows the executable: the object lists of
ProcessLineOfSightSector get the camera-ignore check; FindGroundZFor3DCoord scans
buildings only; TestLineOfSight skips see- and shoot-through surfaces (upstream tests
only those); GetIsLineOfSightClear walks a row or column from the origin's sector;
CPhysical::Add does not clamp to the map. No vehicles or peds are held, so their lists
are empty. tools/prepare_world_lines_oracle.py runs the original code in Unicorn over
the player's own map and tests/collision_world_comparison.cpp matches every query bit
for bit (CMake options SA_LINES_EXE and SA_LINES_CONTENT); only generated fixtures are
written. Details: docs/notes/line-tests.ru.md.

## Follow camera (FollowCamera.*)

`Source/SaGameCore/{Public/FollowCamera.h,Private/FollowCamera.cpp,
Private/FollowCameraFollowPed.cpp,Private/FollowCameraMath.h}` port the on-foot PC follow
camera from the gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`): the player part of
`CCam::Process` (0x526FC0), `CCam::Process_FollowPed_SA` (0x522D40),
`CCamera::CameraColDetAndReact` (0x520190) and their helpers. gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used only as a map of names, structure
offsets and enums; no upstream code was copied.
Divergences of upstream from the executable, by address:

- `CCam::Process`, `Process_FollowPed_SA`, `Process_FollowPedWithMouse`,
  `CameraColDetAndReact`, `ImproveNearClip`, `HandleCameraMotionForDucking` are not reversed
  upstream (they call the original). In 1.0 US `Process_FollowPedWithMouse` (0x50F970) is
  unreachable: CCam::Process calls it only while the byte at 0x8CCF00 is zero, and that byte
  is 1 in the image and never written.
- `Process_FollowPed_SA` scales the vertical mouse movement by `m_fMouseAccelHorzntl`
  (0xB6EC1C); `m_fMouseAccelVertical` is not read.
- Upstream's `ConeCastCollisionResolve` (0x51A5D0), `SetColVarsPed` (0x50CC50),
  `ResetDuckingSystem` (0x50CEF0) and `GetVectorsReadyForRW` (0x509CE0) match the executable.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Cam.cpp | `2df8f5b892109c4f71173b09558877dbdc79ef0ec6cf3fb15bbfcce9962a214d` |
| Cam.h | `515476edf31e6f1edff188a23a45e185aec5cbeb0eed931c69c7c1e75ae0f928` |
| Camera.cpp | `bf288196f8c432dc10d48e93325fdd6225ea4b243dade012162088096f185f2e` |
| Camera.h | `8c293033729017d6853f1ec240895b1266b64e986ebbf2152de02927be8992a2` |
| Collision/Collision.cpp | `58e0e6660488082d1c01824a7d501f5ec1cb3db487c9efe6db6b4147ad803890` |
| Collision/Collision.h | `a2fc16a3f0ebd5e9e9997c4283faaf3c8ac8d5607c8997689f0a0b17074b4243` |
| Tasks/TaskTypes/TaskSimpleClimb.cpp | `3e70504b7b9a7a02b47b3038b3621340e4fdd4e242ef2bb62ae58611a60234fb` |
| Enums/eCamMode.h | `82928bdc33732dd2a300e295f7b449dd8bb5764fdc79136e111fbe33912e28b9` |

## Walking ped physics

`PedPhysics.h` and `PedPhysicsControl.cpp`, `PedPhysicsCollision.cpp`,
`PedPhysicsWorld.cpp` port from the gta_sa.exe 1.0 US disassembly the physics part of
CPed::ProcessControl (0x5E8CD0), CPhysical::ProcessControl (0x5485E0) with ApplyFriction,
ApplyGravity and ApplyAirResistance, CPed::UpdatePosition (0x5E1B10), the tail of
CPed::CalculateNewVelocity (0x5E526E), CPed::SpecialEntityCalcCollisionSteps (0x5E3E90),
CPed::ProcessEntityCollision (0x5E2530), CPhysical::ProcessCollision (0x54DFB0),
CheckCollision (0x54D920), ProcessCollisionSectorList (0x54BA60), ApplyCollisionAlt
(0x544D50), ApplyFriction (0x5454C0), ProcessShift (0x54DB10), ProcessShiftSectorList
(0x546670), CMatrix::Reorthogonalise (0x59B6A0) and the collision and shift passes of
CWorld::Process (0x5684A0), plus the ped collision model of CTempColModels::Initialise
(0x5BAB5C). gta-reversed at revision afbc26d70675b9138b740b857ffdcaeaa7c5ca7c was the
map of names and layouts; it has no source for the CPed functions above:

| Source | SHA-256 |
| --- | --- |
| Entity/Physical.cpp | `3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704` |
| Entity/Physical.h | `74d9c25c813835682e9cb1408c58753cd21d5e72a41fe3a52f757e9a9aeae892` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |
| Entity/Ped/Ped.h | `0b2225d814ece076babd3a34e08cf72070b9cdf7137c52fb2f1116faa441d339` |
| World.cpp | `ab5e2bf168f2045a893b7a376de366619f50765f8bc86b2d076db4c2b2a631b8` |
| Collision/TempColModels.cpp | `bb571dfce63a760ea67d5cb04f22c75ff0e26021e3e1fce91094e66fbed28a10` |

Where upstream differs the port follows the executable: CPhysical::ProcessShift damps a
ped that hit a wall when it stands on no physical (0x54DB74; upstream only when it
does); ProcessShiftSectorList moves a ped by 1.5 * depth clamped to 0.005..0.3 once
(0x546B12; upstream adds it twice); CPhysical::ProcessCollision clamps the sub-step time
to at least 1e-5. CCollision::ProcessColModels walks face groups from the one next to the
count, the reverse of file order (0x418B27); CollisionModels.cpp now does the same.
tools/prepare_ped_physics_oracle.py runs the original code in Unicorn on the player's own
collision files and tests/ped_physics_behavior.cpp matches every frame bit for bit (CMake
options SA_PED_PHYSICS_EXE and SA_PED_PHYSICS_CONTENT); only generated fixtures are
written. Details: docs/notes/ped-physics.ru.md.

## Animation manager (CAnimManager, AnimManager*)

`Source/SaGameCore/{Public/AnimManager.h,Public/AnimManagerMoveAnims.h,
Private/AnimManager*.cpp,Private/AnimManagerTables.h}` port CAnimManager's
association definitions and groups, AddAnimation, AddAnimationAndSync,
BlendAnimation, RpAnimBlendClumpGetAssociation and the world shift of
CPed::CalculateNewVelocity from the reviewed gta_sa.exe 1.0 US disassembly
(SHA-256 `237dcd1b…e059`). gta-reversed revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` served as a map of names, structure
layouts and addresses.

`AnimManagerTables.cpp` reads the stock definition table (0x8AA5A8): group and
block names, model index, clip names and animation descriptors (ids and flags),
from the player's own executable when the game starts (`ExeTables.h`); the
repository holds none of it. gta-reversed lists the same values in `Animation/AnimAssocDefinitions.cpp`,
`AnimAssocAnimations.h` and `AnimAssocDescriptions.h`, except that the
executable's bike descriptor array (0x8A7F70) is read with 15 entries by the
bmx, mtb and choppa groups where upstream lists 12. Where the executable and
gta-reversed differ, the port follows the executable:

- 0x4D470A: BlendAnimation stores a partial clip's new fade only when it is
  smaller than the current blend delta (`<`); upstream writes `<=`.
- 0x4D3BA0: AddAnimAssocDefinition skips occupied slots and stops at 0x91
  definitions; upstream increments the count unconditionally.
- 0x5B7507: CFileLoader::LoadPedObject finds a ped's group with a
  case-sensitive `strcmp` and falls back to the definition count.

No game data, executable bytes or derived fixtures are committed besides the
names and numbers of that table. The optional oracle
(`tools/prepare_anim_manager_oracle.py`) pins these upstream source SHA-256
values:

| Source | SHA-256 |
| --- | --- |
| Animation/AnimManager.cpp | `fb7c6f573ac114ddaa5f21317c9acebb9be17eff2a07c577aa278c866445b4c8` |
| Animation/AnimManager.h | `b1f05af65159a9d61d604d62d2856c33aea6d23c1ca52f00b1784958e52a9fef` |
| Animation/AnimBlendAssocGroup.cpp | `8697643daaae543540c527653df35f3cccc899fdb8b8a5392a976a951ffd15d0` |
| Animation/AnimBlendAssocGroup.h | `e6c034230f95d373c5a10598bf18b7febfc3eaccdfe04494c5269b131096099a` |
| Animation/AnimBlendStaticAssociation.cpp | `6d0ad03515466b1a9c6ddefccb2e3b6106f2d7693a6a49a9d895d923a9ccba94` |
| Animation/AnimBlendStaticAssociation.h | `520fe432a1c3e5ecc8f572147b55435f7a58e6551397f6af8fabf0139b320cc4` |
| Animation/AnimAssocDefinitions.cpp | `6566e8f715c8badb419d10fb9ad67afc7f1b6f5dca297f38620f3c894b7f176f` |
| Animation/AnimAssocDescriptions.h | `eb5b72ace92d0780e9b6a81afa6c61cb602b1026043bbeb6c025ef8f3889c0c1` |
| Animation/AnimAssocAnimations.h | `802200cf3e110b01ba841c1bd88878e3b0827a71b2a2289153476750fe59194a` |
| Animation/AnimationStyleDescriptor.h | `a17a3312639d7434d30ffe0d9c813752e6e846d4763f3056c4a9dbb5d7013178` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |

## Camera cone cast (CameraCollision)

`Source/SaGameCore/{Public/CameraCollision.h,Private/CameraCollision.cpp}` port the camera
cone cast from the gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`):
`CCollision::BuildCacheOfCameraCollision` (0x41AC40), `CameraConeCastVsWorldCollision`
(0x41B000) and the routines they call. gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used only as a map of names and of the
CColCacheEntry layout; no upstream code was copied.
Divergences of upstream from the executable, by address:

- `CameraConeCastVsWorldCollision`: the bisection tests the new range after updating it
  (0x41B13C); upstream tests the range taken before the update (one more step).
  0xB6EC6C receives the last sphere's radius (0x41B16B), not the fraction.
- `CheckCameraCollisionObjects` (0x41AB78..0x41AB8E) skips an object when the camera
  ignores it *or* it is pIgnoreEntity; upstream joins the two tests with `&&`.
- `SphereCastVsEntity` (0x419F00) walks spheres, triangles without face groups and boxes
  from the last to the first, and face groups from the last of the file (they are read
  backwards from the triangle array); upstream walks forwards. The back-face test needs
  `|normal.z| < 0.05` (0x41A2EA); upstream writes `std::abs(normal.z < 0.05f)`.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Collision/Collision.cpp | `58e0e6660488082d1c01824a7d501f5ec1cb3db487c9efe6db6b4147ad803890` |
| Collision/Collision.h | `a2fc16a3f0ebd5e9e9997c4283faaf3c8ac8d5607c8997689f0a0b17074b4243` |
| Camera.h | `8c293033729017d6853f1ec240895b1266b64e986ebbf2152de02927be8992a2` |

## On-foot jump (PedJump)

`Source/SaGameCore/{Public/PedJump.h,Private/PedJumpInternal.h,Private/PedJumpSimple.cpp,Private/PedJumpTasks.cpp}`
port CTaskComplexJump, CTaskSimpleJump, CTaskSimpleHitHead, CTaskComplexInAirAndLand,
CTaskSimpleInAir, CTaskSimpleLand, the part of CTaskManager that runs them and
CStats::GetFatAndMuscleModifier(STAT_MOD_2) from the gta_sa.exe 1.0 US disassembly (SHA-256
`237dcd1b…e059`). gta-reversed (`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used only as a
map of names and task layouts; no upstream code was copied. Divergences of upstream from the executable, by address:

- `CTaskSimpleJump::Launch`: the squared horizontal speed is compared with the square of the
  launch speed (0x679CBB); upstream compares it with the speed itself.
- `CTaskSimpleJump::StartLaunchAnim`: on a steep-slope surface with the ped facing up the
  slope the direction check is skipped (0x67D817); upstream also evaluates
  `IsPlayerAllowedToGoInThisDirection` there.
- `CPhysical::ApplyMoveForce` multiplies by `1 / mass` (0x542A0D); upstream divides by the mass.
- `CTaskManager::ManageTasks` runs the primary tree up to 11 times (0x681C81); upstream 10.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Tasks/TaskTypes/TaskComplexJump.cpp | `6715549cfff9508c8eaac4f0caca281f9cb5e3ff6e903c534678d36d62267aa8` |
| Tasks/TaskTypes/TaskSimpleJump.cpp | `eea24e5622f41055edee2802ad2793f3bfcd6f1507582c8155c281a293169c93` |
| Tasks/TaskTypes/TaskSimpleJump.h | `026eaaed9f12173c59cf6054c2aa52291ef85e1f653a0636fa74fca9116ff582` |
| Tasks/TaskTypes/TaskComplexInAirAndLand.cpp | `173fcb7178d554220ce9d93a2b17177bfeef83fc6d022266d0c8e23c8994db68` |
| Tasks/TaskTypes/TaskSimpleInAir.cpp | `8df466e0a02768c7d6b4fbf8141a9e07a86d2176e225c574983d9c58664c3085` |
| Tasks/TaskTypes/TaskSimpleLand.cpp | `4fd1ba7d5a790c4c5fea8399ead7bd52de4fea2dee9b74efb68f4c446bc185c9` |
| Tasks/TaskTypes/TaskSimpleHitHead.cpp | `a20d5d32b9c158d450581071e7f5a8ec9d85f9db2113ddf69884ab0a81f3a17d` |
| Tasks/TaskManager.cpp | `3fef1479932581dd620e4162830d0da567c1cecc5ac21d55f4b27ebf8f5e566e` |
| Entity/Physical.cpp | `3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704` |

## CJ's clothes (Clothes, ClothesBuilder, ClothesTextures)

`Source/SaGameCore/{Public/Clothes.h,Public/ClothesBuilder.h,Private/Clothes.cpp,
Private/ClothesBuilder.cpp,Private/ClothesTextures.cpp}` port CPedClothesDesc, CClothes and
CClothesBuilder (CreateSkinnedClump 0x5A69D0 and everything it calls, texture compositing
included) from the gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`). gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used as a map of names, enums and the
CPedClothesDesc layout; no upstream code was copied.
Divergences of upstream from the executable, by address (details in docs/notes/clothes.ru.md):

- `CClothes::Init` (0x5A80E1, 0x5A80EA) sets PlayerClothes texture keys and dependent model
  keys to 0xFFFFFFFF; upstream sets 0.
- `CreateSkinnedClump` change flags (0x5A6B84..0x5A6C25): 0x8D0AA4 = fat/muscle changed,
  0x8D0AA5 = that or a model key, 0x8D0AA6 = a texture key; upstream mixes them up.
- Blend ratios (0x5A42B0) multiply by 0.00125 and 0.001; upstream divides.
- `BlendGeometry` (0x5A4940): per-axis sum orders, RwV3dNormalize of the normals, weight
  renormalisation `((w3+w2)+w1)+w0` only with a fifth bone; upstream indexes weights by
  `i + wi` and does not normalise.
- `BlendTextures` (0x5A5820, 0x5A59C0, 0x5A5BC0): truncating `_ftol` of single-precision
  sums; the one-source blend gives every pixel the alpha of the first target pixel;
  upstream's loops decrement the outer counter.
- `PlaceTextureOnTopOfTexture` (0x5A57B0) counts the source's pixels; upstream the target's.
- `LoadClothesFile` (0x5A7B30) compares lower-case tags with `_stricmp` and reuses the last
  tag for an unknown one; upstream compares upper-case names exactly.
- `PreprocessClothesDesc`, `ConstructGeometryArray`, `ConstructGeometryAndSkinArrays` and
  `ConstructTextures` are not reversed upstream.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Clothes.cpp | `161e90047f7357292ab16b79c8070ab2bce033866980a2f6fc2f1e8dd463a8af` |
| Clothes.h | `d7cc9d2b576c70695fb1a734eb2adfe58ab1ecb339c81e60d58d842b67a1b388` |
| ClothesBuilder.cpp | `7da868769ff15b7b8d5cd04774b8a49d674ca847bc70d9cd20048763df4493d7` |
| ClothesBuilder.h | `4a190a6f73fc2a331c984d672464e2172b586bb923c3ac2f0b25fd198a208a7e` |
| PedClothesDesc.cpp | `84583b4770241241cf53232c8f9c62fae88f1c2ecd1a4a65a2db51e23250091e` |
| PedClothesDesc.h | `a88240dd6a493856993dea39d1d3e8a98016ab5cbcc534a408232812b6fe4e01` |

## Ped fall and get-up (PedFall)

`Source/SaGameCore/{Public/PedFall.h,Private/PedFallTasks.cpp,Private/PedFallEvents.cpp,Private/PedFallDamage.cpp}`
and the additions to the PedJump files port CTaskSimpleFall, CTaskSimpleGetUp, the
MakeAbortable methods of the jump's tasks, the in-air part of CEventScanner::ScanForEvents,
CPedGeometryAnalyser::IsInAir, CEventInAir, the CEventGroup / CEventHandler / CEventHandlerHistory
logic for that event, the two CTaskManager primary slots the fall uses, the landing damage
events of CPed::ProcessEntityCollision and CPed::GetLocalDirection from the gta_sa.exe 1.0 US
disassembly (SHA-256 `237dcd1b…e059`). gta-reversed (`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`)
was used only as a map of names, enums and layouts; no upstream code was copied. Divergences of upstream from the executable, by address
(details in docs/notes/ped-fall.ru.md):

- `CPedGeometryAnalyser::IsInAir` (0x5F1DCA..0x5F1E15) tests a 0.15 m sphere 1 m below the
  position and a touching sphere means "not in the air"; upstream tests at the position and
  returns "in the air" when the sphere touches.
- `CPedIntelligence::GetActivePrimaryTask` (0x4B85B0) reads slots 0, 1 and 2; upstream reads
  slot 0 three times.
- `CEventHandler::HandleEvents` (0x4C3F86) calls `GetHighestPriorityEvent` once, before
  `TickEvents`; upstream twice.
- `CTaskSimpleFall::StartAnim` (0x67CABA) and `ProcessFall` (0x678600) call `SetCurrentTime(0)`
  and set the playing flag by hand; upstream calls `Start(0)`.
- `CEventScanner::ScanForEvents` and the landing damage of `CPed::ProcessEntityCollision` are
  not reversed upstream.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Tasks/TaskTypes/TaskSimpleFall.cpp | `fd67ef3ca3ef3bf636e220ce230df3d07350e7e91c27087385ad616d512ae91f` |
| Tasks/TaskTypes/TaskSimpleGetUp.cpp | `87bbfdebfb7910521d9daca58136138a638b40a85aeaec8e8baedfbe40d838e4` |
| Events/EventInAir.cpp | `772709df2cc2c6ec35c4568fb7eb7c1e4cc7117a7536115a2ac70b85123f8efb` |
| Events/EventHandler.cpp | `cab04dcbe31807fcecc4817d6278030faffc5baf8e76f9abb6394b3df6b13f8b` |
| Events/EventGroup.cpp | `ee73f2218f8d14b45d2748ef69c5fc83de9076ad1e26b0361369bd8f513fe767` |
| Events/EventHandlerHistory.cpp | `d40f8852759df3ec43b0ad24439c42b1dfef60a4328507ae5cf705afbf09d405` |
| Events/EventScanner.cpp | `5e73ef9864cb794d46283d0a0c98015c265c47ce681528ae2f669e621b008007` |
| PedGeometryAnalyser.cpp | `fd0f19c9f090953745611816a97da83bebb557e8ca1b793a71b5e5df77872efb` |
| PedIntelligence.cpp | `b83117fac85d16343cb9472068204a669c5c597c2fb892036cfa6982b38984bb` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |

## Moving objects (ObjectPhysicsForces.cpp, ObjectPhysicsCollision.cpp, ObjectPhysicsWorld.cpp, CollisionWorldMoving.cpp)

The CPhysical and CObject routines with an object as `this` were ported from the gta_sa.exe
1.0 US disassembly; gta-reversed (revision `afbc26d7`) served only as a map of names and
field offsets, and no upstream code was copied.
Divergences of upstream from the executable, by address (details in
docs/notes/objects-move.ru.md):

- `CObject::SpecialEntityPreCollisionStuff` (0x59FFDD): a knocked-down lamp post remembers a
  vehicle in `m_pEntityIgnoredCollision` and returns at once for a ped; upstream swaps them.
- `CObject::SpecialEntityCalcCollisionSteps` (0x5A0646): liftable, small-box and fence objects
  use half their smallest box side; upstream the largest.
- `CPhysical::ApplyCollision(CEntity*, CColPoint&, float&)` (0x543727) and
  `ApplySoftCollision(CEntity*, ...)` (0x5439D8): the point mass uses the squared length of
  cross(point - centre of mass, normal); upstream squares the normal.
- `CPhysical::ApplySoftCollision(CPhysical*, ...)` (0x54B954): between two bodies that turn
  the other body leaves its safe position (UnsetIsInSafePosition inlined); upstream does not.
- `CPhysical::ProcessShiftSectorList` (0x5467A2): the after-wall filter is per entity;
  upstream keeps it false for the rest of the list once set.
- `CPhysical::ApplyCollision(CEntity*, CColPoint&, float&, float&)` (0x549A48): the 0.01
  limit on the ped's normal speed is compared as a double.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Entity/Physical.cpp | `3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704` |
| Entity/Physical.h | `74d9c25c813835682e9cb1408c58753cd21d5e72a41fe3a52f757e9a9aeae892` |
| Entity/Object/Object.cpp | `3ff960c03a3f23f5f05a44c322b4049a408fc6b6cdf62388db705f7b8ca785dc` |
| Entity/Object/Object.h | `7c97a51719653186e505c8326bb487308a0ac7d02e9092a43e93c4d2ae4e4e93` |

## Automobile physics (VehiclePhysics*)

`Source/SaGameCore/{Public/VehiclePhysics.h,Private/VehiclePhysicsInternal.h,
Private/VehiclePhysicsControl.cpp,Private/VehiclePhysicsWheels.cpp,
Private/VehiclePhysicsCollision.cpp}` port the physics of CAutomobile::ProcessControl
(0x6B1880), the CPhysical collision and shift passes against buildings and the physics part of
CAutomobile::PreRender from the gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`).
gta-reversed (`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used as a map of names and of the
CAutomobile, CVehicle, CPhysical and tHandlingData layouts; no upstream code was copied. Divergences of upstream from the executable, by address
(details in docs/notes/vehicle-physics.ru.md):

- `CVehicle::ProcessWheel` (0x6D6C00): "already skidding" is the static 0xC1CDAC, initially
  0, never reset and shared by every vehicle; upstream (without its bug fix) starts a local at
  `true` on every call.
- `CAutomobile::ProcessAI` (0x6B4D0D): the steering factor's CRT `asin` runs at single
  precision; upstream calls `std::asin` in double.
- `CAutomobile::UpdateWheelMatrix` (0x6AA290) is not reversed upstream.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Entity/Vehicle/Automobile.cpp | `0c3283afecf3cb20d9ba62c0c16b2da0869a5e5820d5087146441fbe6aa1d8db` |
| Entity/Vehicle/Automobile.h | `1a4af1507726c43aea3a38cf888c08d67194c2d6005c30c9c389871395381fbf` |
| Entity/Vehicle/Vehicle.cpp | `9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042` |
| Entity/Vehicle/Vehicle.h | `7a4aff5d15ba20e624134f2136f11c3d8f2f298d1f1d33db23957a57aa98b69d` |
| Entity/Physical.cpp | `3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704` |
| cTransmission.cpp | `ab3049d8bfb1749b0481b8ddbf320e7817909a379d3d0fc7b5f1a3cdf952fa68` |

## Interface: CFont, CHud, CRadar and the pause menu

`Source/SaGameCore/{Public,Private}/{UiDraw,GxtText,Font,Hud,Radar,FrontendMenu}.*` and
`Private/FrontendScreens.cpp` port CSprite2d's 2D primitives, CHudColours, CText (GXT main
table), CFont, CHud (the on-foot player info block and the radar frame), CRadar and
CMenuManager (pause menu, map page, settings pages) from the gta_sa.exe 1.0 US code
(SHA-256 `237dcd1b…e059`), using gta-reversed revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` as the map of names, addresses and layouts. Details checked against the disassembly rather than
upstream:

- `CHud::DrawPlayerInfo` (0x58EAF0) is not reversed upstream; the clock, the health, armour and
  breath bars, the money, the weapon icon and the three inlined fade state machines follow the
  executable. The fade step is `ftol(timeStep * 0.02f * 1000)` (19 at a step of 1) and the
  fade-out compares the timer signed; state 5 (set by `ReInitialise`) never changes.
- `CStats::GetFatAndMuscleModifier(STAT_MOD_10)` (0x559AF0) is the constant 176, the health
  bar's full width.
- `CSprite2d::DrawBarChart` (0x728640) clamps progress below 0 only and fills to
  `x + width * (progress * 0.01)`.
- `CMenuManager::DrawBackground` (0x57B750): the background sprite per screen and its rect come
  from the executable's two jump tables; upstream's rect switch is a decompiler artefact.
- `CMenuManager::Initialise` (0x5744D0) map origin clamps and the map zoom limits (1100/300) in
  `AdditionalOptionInput` (0x5773D0).
- The screen table `aScreens` (0x8CE008, 44 screens) is read from the player's own executable
  when the game starts (`ExeTables.h`), not from upstream's `FrontendScreensPC.h`; the repository
  holds none of it.
- `CFont` (0x7187C0..0x71A820) and, in `CMenuManager`, the map pan of `AdditionalOptionInput`,
  the option clicks of `UserInput` (0x57FD70), the default item positions of the standard menus
  and the mouse cursor are written from the instructions and checked by the `font` and frontend
  oracles (ADR 0144).
- `CRadar::DrawRadarMask` writes the radar disc into the z buffer; the port clips the tile
  polygons to the same 24-gon instead (`ClipRadarPoly`, 0x585040, is not reversed upstream).

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Font.cpp | `9939fe4afdeaa1976a1d0427d199289ff028939057d689fb18260815ade1fb49` |
| Font.h | `ba20920196b3ace46fa6404bca0c51d37ad95910bd282e42166b9975e8db8c80` |
| FontSpecifiers.h | `a95739de95caa9a60177f5ffc467c458213f1342b71ccf060907cee0d95fe43a` |
| Hud.cpp | `56bd6d4a917290b1a385e3103c800b1991948a342b923213e19fab625458522d` |
| Hud.h | `79281d4af6081a87676aa178f11fb77ed5003c1aa0a6a09965b8767e1a9209fa` |
| HudColours.cpp | `1abc2180d34cd66dcf8b39c9119facc6fefa35b5909bf14dcca8d6e228d24d32` |
| HudColours.h | `7253c793e8906455c6113d9b9bcbdad31b5c7ccd2163b559df5771d3ca63b3e9` |
| Radar.cpp | `3dda96a0cf286f3a50eac23d7fd1790bbd02b25dac2140dd0d57670c40ba8895` |
| Radar.h | `1e98274eadab24414eace5d450724179a425f06503129c58b079ecfdc5507c76` |
| Sprite2d.cpp | `9ede49e2a3c296d75780857f40ab2a79bf2197fc9fc3f21c9472e6aa36abb1bd` |
| Sprite2d.h | `ee32c8bb9d2ab4089fa71683113e6dfe2398b92cf4d5e890bdd6c43d10284592` |
| MenuManager.cpp | `bc29aa3d3ac586849f444d598ba1fa56296aa443427fe0d593a7731d9fad8d38` |
| MenuManager.h | `55187c5a72b9797cf5438ca98054b4d1086c0fbc5ee7d24139348fb5912cb004` |
| Frontend/MenuManager_Draw.cpp | `088e89cdb40fd13b523a8405a1a17622cbf5a72ae386b53be7c2db1a05b42a7f` |
| Frontend/MenuManager_Input.cpp | `2b8a1b1b1500d2494f59d70ebe65bfb810adb972035110f841354fdd803b57b1` |
| Frontend/MenuManager_Pages.cpp | `8cf8840d977a0328a00b61d471a55176a77a65ecb393eedec43a85c6816fc540` |
| Frontend/MenuManager_Process.cpp | `808b0d755b9a426bd2319edffe26b299a8e37a0c7a51b8ec3eb2ffe4cdaeb226` |
| Frontend/MenuManager_Internal.h | `0214161b74132aa76a7bab326d975d4dbb5648c49603aa80f21910e3ea0eee53` |
| Frontend/FrontendScreensPC.h | `8e5c786a4bec67eceb6f4c37bd12df81add407cc9a89bb6ee8174f3128307ed4` |
| Text/Text.cpp | `91686264576342d972cbf237ce30d04e040036c4297cd022810fedae11304ac8` |
| Text/KeyArray.cpp | `49b1e5b57040e9ef31b1b4eb4abe7f6d0f44960aaf49166ac1c96b238776a529` |

The textures, fonts.dat and american.gxt are read from the player's converted content at run
time and never copied into the project.

## Ped damage and death (PedDamage, PedDeath)

`Source/SaGameCore/{Public/PedDamage.h,Private/PedDamage.cpp,Private/PedDeath.cpp}`, the damage
events of `Private/PedFallEvents.cpp` and the damage branches of `PedJumpTasks.cpp` /
`PedFallTasks.cpp` port CEventDamage::AffectsPed, CPedDamageResponseCalculator, the world-damage
part of CEventHandler::ComputeDamageResponse, CEventDamage::ComputeDeathAnim, CTaskComplexDie,
CTaskSimpleDie and CTaskSimpleDrown from the gta_sa.exe 1.0 US disassembly (SHA-256
`237dcd1b…e059`). gta-reversed (`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used as a map of
names and layouts; no upstream code was copied.
Divergences of upstream from the executable are listed in docs/notes/ped-damage.ru.md (the
TASK_SIMPLE_FALL and TASK_SIMPLE_GET_UP branches of ComputeDamageResponse, the flag CTaskSimpleDie
clears).

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Events/EventDamage.cpp | `42aaea96b55148f175c882d8c44f36fcb2ecdc17b9f56796a308bc20e9780661` |
| PedDamageResponseCalculator.cpp | `c1434ff8831298d48c8f948c78c449ee077f55723732da720fb9dd6bda6c800d` |
| Events/EventHandler.cpp | `cab04dcbe31807fcecc4817d6278030faffc5baf8e76f9abb6394b3df6b13f8b` |
| Tasks/TaskTypes/TaskSimpleDie.cpp | `aab3383d0568a3ef0aacada9ffe25d518352ad37313c3387b3eb3189212c444f` |
| Tasks/TaskTypes/TaskComplexDie.cpp | `da40afb0c7628b2a39c2b45311f4c0858dce50918eb85bd8b7aceacd25abb342` |

## Ped in water, dummy objects and per-vertex ped light

`Source/SaGameCore/Private/{PedBuoyancy.cpp,PedSwim.cpp,DummyObjects.cpp}`,
`Public/DummyObjects.h` and the water events of `PedFallEvents.cpp` port CPed::ProcessBuoyancy,
the ped branch of cBuoyancy, CPlayerPed::HandlePlayerBreath, CEventInWater, CTaskComplexInWater,
CTaskSimpleSwim and CPopulation's dummy objects from the gta_sa.exe 1.0 US disassembly (SHA-256
`237dcd1b…e059`) with gta-reversed (`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) as the map of names
only. CTaskSimpleSwim::ProcessControlInput is checked bit for bit against the executable by
`tools/prepare_swim_control_oracle.py`; its earlier upstream-shaped code was rewritten from the
instructions (docs/notes/gta-reversed-provenance.ru.md). Details and divergences: docs/notes/ped-water.ru.md,
ped-objects.ru.md, ped-lighting.ru.md.

| Source | SHA-256 |
| --- | --- |
| Tasks/TaskTypes/TaskSimpleSwim.cpp | `5d63d5454f8a7b8fe36fd95ab7d669001cf75edab5dd33613e86a3d47e09a6f3` |
| Entity/Ped/PlayerPed.cpp | `42dd0c79c9e0fdba06696a33f7bac9737285c42f3c6342d73d7088f4b652436b` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |
| Tasks/TaskTypes/TaskComplexInWater.cpp | `ec69659ae219e92f6247da0456f6a73294c1a36516b640a1f0db39ca15da6bd0` |
| Buoyancy.cpp | `cade74af90d740e6dac6d6a24681f1d90ffa6489e691480450183be86e2fbd3a` |
| Population.cpp | `3b139d2c23810d3356dee85626f0700b1ce431b24729e9ec0d91e1b9cd133383` |
| Events/EventInWater.cpp | `d7ac7731258f599d60ab8e8a9f43754cab35902fe9d5523a46d2d5644e8a2018` |
| Entity/Dummy/DummyObject.cpp | `76533ac8b394136ec516443e1ed5b58b74af52895efcd35f4ae0af76d8e6377d` |

## World streaming, level files, entries/exits and ambient peds (P7)

`Source/SaGameCore/{Public,Private}/MapData.*`, `WorldStreaming.*`,
`WorldStreamingRequests.cpp`, `CollisionWorldStreaming.cpp`, `EntryExits.*` and
`Population.*` port CFileLoader's level/IDE/IPL loading and LinkLods, CStreaming's request,
channel and removal rules, CIplStore, the CWorld sector lists of buildings and dummies,
CEntryExitManager/CEntryExit and CPopulation's ambient ped creation and removal. The gta_sa.exe
1.0 US disassembly (SHA-256 `237dcd1b…e059`) was read directly for LinkLods (0x5B51E0),
CEntryExitManager::GetEntryExitIndex (0x43EFD0), CPopulation::AddToPopulation (0x614720,
budget and placement checks), CPathFind::GeneratePedCreationCoors (0x44E790) and
TakeWidthIntoAccountForCoors (0x44DA30); gta-reversed revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` served as the map of names and control flow
for the rest. No upstream code was copied verbatim. Details and divergences: docs/notes/streaming.ru.md.

| Source | SHA-256 |
| --- | --- |
| Streaming.cpp | `1046cb54fff2a5d863a12951b2d16b04c619a388b703a90213e3752d78b391f0` |
| Streaming.h | `fb74956207fca01b02d39362d3d1a6d1e781b4f86c048db93b14c6098ea38ea8` |
| StreamingInfo.cpp | `83071acb3e049cde5a3e3ac3a46534de239c97e8789d4395db38964c90221866` |
| StreamingInfo.h | `74f7e2426db451badb0866b75d144bd8b67e6fff62dd51b80a704433f138e259` |
| IplStore.cpp | `d90ed3edbd8c3c13b7b6274c96b3174a30b0cab7923ffe64d2d9acf475243366` |
| IplDef.h | `26142d3c45ff0be03352df0ad0c4a488c8963d7e00215a1a1b738ab03141ea9d` |
| FileLoader.cpp | `68e06bff37bf42e6c51a681e79179411894ec0ce61f852966a2bb2676e22db46` |
| tBinaryIplFile.h | `a79ad58ec9a6d3e3211030738a40ced216eee417b9d1530ea29e1089d1e9b854` |
| Models/TimeInfo.cpp | `ff0e29b2431fe5429b1299469396e76dc59fbfffa975d2471e5a057e210f9108` |
| Entity/Entity.cpp | `2ab067e3a0dde6a802adce114e573bf38aca68b8bfcf3af21be8ca84b9da1c25` |
| World.h | `09e6e9e8bdcc279df04d2ad5ec005c8edc96be327eecea39bb9149e2400d94af` |
| Core/Rect.cpp | `a1faaaa8d8f552cc9243606b6ea7d0c5ee28fbe2471d5ed7786fadbec6cce86c` |
| EntryExit.cpp | `0cf95ed92fa88378d4cb03d779f2f24e6225b8a400e337976108c24248f20391` |
| EntryExitManager.cpp | `6dcc97941410fd66b292c5c89dc7f6563b50e2461fb201aee01ce2808ae7f15f` |
| Population.cpp | `3b139d2c23810d3356dee85626f0700b1ce431b24729e9ec0d91e1b9cd133383` |

## Weapons: CWeaponInfo, melee.dat, CWeapon and a ped's weapon slots

`Source/SaGameCore/Private/{WeaponInfo.cpp,MeleeData.cpp,DataScan.cpp,Weapon.cpp,PedWeapons.cpp}`
and `Public/{WeaponInfo.h,Weapon.h,PedWeapons.h,WeaponFire.h}` (with `Private/WeaponFire.cpp`)
port CWeaponInfo (Initialise, LoadWeaponData and
its lookups), CTaskSimpleFight::LoadMeleeData, CWeapon (Initialise, Reload, Update, the ammo and
state part of Fire), CPed's weapon slots, CPlayerPed::ProcessWeaponSwitch, CWeapon::FireInstantHit (not reversed
upstream) and CCamera::Find3rdPersonCamTargetVector from the gta_sa.exe
1.0 US disassembly (SHA-256 `237dcd1b…e059`) with gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) as the map of names and layouts; no upstream code
was copied verbatim. Details and divergences:
docs/notes/weapons.ru.md.

| Source | SHA-256 |
| --- | --- |
| WeaponInfo.cpp | `b6b3e50b7b088f65dd0bdb172a19b0cdd2a899c46435ede7743e96f9e18744ee` |
| WeaponInfo.h | `01c0911b419ecc5b530d5587b40f17fbce79dad6126480b25066872a8979c139` |
| Weapon.cpp | `4aec40e808c686f554cf2d6f3328f2ab0d699a3d6b5e2a48a1917bf0542a845f` |
| Weapon.h | `e0f633f34800f140a211ac1c4abfd1a57ada48510eed56254f82edfc46bfcb10` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |
| Entity/Ped/PlayerPed.cpp | `42dd0c79c9e0fdba06696a33f7bac9737285c42f3c6342d73d7088f4b652436b` |
| Camera.cpp | `bf288196f8c432dc10d48e93325fdd6225ea4b243dade012162088096f185f2e` |

## Cutscenes

`Source/SaGameCore/{Public/Cutscene.h,Public/CutsceneUi.h,Private/CutsceneFiles.cpp,
Private/CutsceneCamera.cpp,Private/CutsceneMgr.cpp,Private/CutsceneUi.cpp}`, the mission tables of
`GxtText.cpp` and `Source/SaUnreal/{Public/SaCutscene.h,Private/SaCutscene.cpp}` port CCutsceneMgr,
CCutsceneObject, the cutscene part of CCamera/CCam (LoadPathSplines, Process_FlyBy and its spline
evaluators), CMessages' brief messages, CHud::DrawSubtitles, the camera fade and borders, the ANPK
branch of CAnimManager::LoadAnimFile, RpAnimBlendClumpInitNonSkinned with the non-skinned
RpAnimBlendClumpFindFrameFromHashKey, CCutsceneObject::SetupLighting and CText::LoadMissionText
from the gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`) with gta-reversed (`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`)
as the map of names, addresses and, for CCutsceneMgr, of its control flow; no upstream code was
copied verbatim. The cutscene audio track table (0x8D0AA8) is data the executable holds. Details and divergences: docs/notes/cutscenes.ru.md.

| Source | SHA-256 |
| --- | --- |
| CutsceneMgr.cpp | `61f1d478a8580159c7df80ba6b1901701d6b22b2031516a731318fddb8a958ae` |
| CutsceneMgr.h | `e57901282fd6f0bc95e540cfee1daaf37e743356377131beb613c19ed6b53876` |
| Entity/Object/CutsceneObject.cpp | `93e5c9636e11003616de9618e4ff24987f3419a2a704390efe125ccae5a9088d` |
| Camera.cpp | `bf288196f8c432dc10d48e93325fdd6225ea4b243dade012162088096f185f2e` |
| Messages.cpp | `f35614fb89bc0dea6a5a14cacce952b1a22ae3ebf79cad1dbd298f76cb9433a5` |
| Text/Text.cpp | `91686264576342d972cbf237ce30d04e040036c4297cd022810fedae11304ac8` |
| Animation/AnimManager.cpp | `fb7c6f573ac114ddaa5f21317c9acebb9be17eff2a07c577aa278c866445b4c8` |
| Plugins/RpAnimBlendPlugin/RpAnimBlend.cpp | `55f255359b0ac7fbae9b4a3104b858f1a466a8f8cfe12f82ed7d5a9da2bc3379` |
| Renderer.cpp | `8f91fecefd17a8b06c17656c1660f89f978c777016cca7c8c549fd16bb1e58a0` |

## Mission script VM (ScriptVm, ScriptWorld, ScriptCommands*)

`Source/SaGameCore/{Public/ScriptVm.h,Public/ScriptWorld*.h,Private/ScriptVm.cpp,
Private/ScriptCommand*.{cpp,h},Private/ScriptWorld*.cpp}` port CTheScripts and CRunningScript
(script space and main.scm chunks, the script pool and lists, CollectParameters,
StoreParameters, ReadTextLabelFromScript, GetPointerToScriptVariable and the other readers,
UpdateCompareFlag, Process and the timers, CMissionCleanup's list,
CGeneral::GetRandomNumberInRange) and the command cases main.scm reaches from the start of the
game and in the missions INTRO, INTRO1, INTRO2 and SWEET1 from the gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`). gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used as the map of names, addresses and
structure layouts; no upstream code was copied.
Divergences of upstream from the executable and of the port from the executable are listed in
docs/notes/scm-vm.ru.md. The parameter layouts and the list of commands without a case come
from the executable through `tools/scm_exe_commands.py`.

| Source | SHA-256 |
| --- | --- |
| Scripts/RunningScript.cpp | `b5e916d500a0f7dc3d53255c7d215020a9adb37fd7528dfc9b07234b3adc18ef` |
| Scripts/RunningScript.h | `709162b54968149b95fcbed542635c5de775a3b1d52f9ebd0ca9484beed20132` |
| Scripts/TheScripts.cpp | `2163a438514bc95414cbb37790535c3e27170bd72420caf734476f5cabde4503` |
| Scripts/TheScripts.h | `0752ee8199640597c0e4cebc5e1e6609948ed236773731cbeb715710cf9871fb` |
| Scripts/SCMChunks.hpp | `96347953c50ac70a34776e48c3cba1d03bfa439a8ebd401d66815daadbbf2e04` |
| Scripts/Commands/MissionCommands.cpp | `cd3e0ea85de3ada1539b84bc500fe8dcb0c6ab3af0d8911d28a392d2a3fbf75d` |
| Enums/eScriptCommands.h | `2c81fd88df8d90809431ad35b8fce470d5ed360ba52a441b57425eeb47021300` |

## Vehicles in the game (VehicleModel, VehiclePad, FollowCameraFollowCar, VehiclePhysicsObjects, CarEnterExit)

`Source/SaGameCore/{Public/VehicleModel.h,Private/VehicleModel.cpp,Public/VehiclePad.h,
Private/VehiclePad.cpp,Private/FollowCameraFollowCar.cpp,Private/VehiclePhysicsObjects.cpp,
Public/CarEnterExit.h,Private/CarEnterExit.cpp}` and the additions to `FollowCamera.*`,
`FollowCameraMath.h`, `VehiclePhysicsCollision.cpp` and `PedPhysicsWorld` port, from the
gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`): CAutomobile::UpdateWheelMatrix
(0x6AA290), the driver's CPad getters (0x53FB80..0x540440) and the PC keyboard layout of
CControllerConfigManager::AffectControllerStateOn_ButtonDown_Driving (0x52F7B0),
CCam::Process_FollowCar_SA (0x5245B0, not reversed upstream) with the car part of CCam::Process,
CCamera::CamControl's car zoom and the vehicle branch of CameraColDetAndReact, the car's object
lists of CPhysical::ProcessCollisionSectorList / ProcessShiftSectorList with
CVehicle::SpecialEntityPreCollisionStuff (0x6D6640), CVehicle::ProcessOpenDoor's door ratios,
CCarEnterExit::GetPositionToOpenCarDoor (0x64E740, not reversed upstream) and
CVehicleAnimGroup::GetDoorOffset (0x6E3D10). gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) was used as a map of names and layouts; no upstream
code was copied. carcols.dat parsing follows
CVehicleModelInfo::LoadVehicleColours (0x5B6890). Details: docs/notes/vehicle-ingame.ru.md.

Upstream source SHA-256 values consulted:

| Source | SHA-256 |
| --- | --- |
| Cam.cpp | `2df8f5b892109c4f71173b09558877dbdc79ef0ec6cf3fb15bbfcce9962a214d` |
| Cam.h | `515476edf31e6f1edff188a23a45e185aec5cbeb0eed931c69c7c1e75ae0f928` |
| Pad.cpp | `d8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9` |
| ControllerConfigManager.cpp | `1b3d3e875e977c8934e138e7896143e4a65c81f361aa188f037beaa10efb863e` |
| Cheat.cpp | `575b051d191f1b3616025c9e70466350b62a4a8edecccd4b456939e1add45bb7` |
| Core/Matrix.cpp | `cb477ccbd90bedced1d1383a04b4381280d8bbc7ad4148c9d194e5f0ea233ebf` |
| Entity/Vehicle/Vehicle.cpp | `9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042` |
| Entity/Vehicle/Automobile.cpp | `0c3283afecf3cb20d9ba62c0c16b2da0869a5e5820d5087146441fbe6aa1d8db` |
| Entity/Object/Object.h | `7c97a51719653186e505c8326bb487308a0ac7d02e9092a43e93c4d2ae4e4e93` |
| CarEnterExit.cpp | `50d859ece212614ece0a4e09892cbc4dcd24e0709bb1a0ab978c6e4794ecdabc` |
| Tasks/TaskTypes/TaskSimpleCarOpenDoorFromOutside.cpp | `44e41afc6aba4df503b1808cc5860c44c1f118aaf85454cfc700b6b9425c6dda` |
| Tasks/TaskTypes/TaskComplexEnterCar.cpp | `7995bc99420383810e12ba812384650036bfb78b52593b9abc647953fc063a61` |
| Models/VehicleModelInfo.cpp | `6a81a2c8c78ebef9848853ab299043ef68708ff0853ed703bc90502193053b60` |
## Audio (P8)

The audio core outside the hardware layer (`AudioData.*`, `AudioDecoder.*`, `AudioSoundManager.*`,
`AudioEntities.*`, `AudioVehicle.*`, `AudioRadio.*`, `AudioEngine.*`, `AudioWeather.*`) was rewritten
from the instructions of gta_sa.exe 1.0 US (SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`) and is checked against the
executable by Unicorn oracles (sound_manager, gun_audio, weather_audio, radio, traffic_audio and the
older audio oracles); the upstream project served as a map of names and addresses only, and
`tools/upstream_similarity.py` finds no shared run of 40 tokens or more with it (ADR 0141,
docs/notes/gta-reversed-provenance.ru.md). The file formats of AUDIO\CONFIG and the stream packs
are described from the executable's loaders (docs/notes/audio.ru.md).

`Source/SaGameCore/Private/ThirdParty/stb_vorbis.inl` is stb_vorbis v1.22 by Sean Barrett,
https://github.com/nothings/stb commit `1ee679ca2ef753a528db5ba6801e1067b40481b8`, file
`stb_vorbis.c` renamed only, SHA-256
`4c7cb2ff1f7011e9d67950446b7eb9ca044f2e464d76bfbb0b84dd2e23e65636`. It is available under the MIT
License or public domain (its own text at the end of the file); this project uses it under MIT,
Copyright (c) 2017 Sean Barrett. The executable decodes with libvorbisfile, so decoded samples may
differ in the last bits.

The frontend menu's audio reports in `FrontendMenu.cpp` follow the executable's CMenuManager and
are checked by the frontend_menu oracle; docs/notes/audio.ru.md lists where the disassembly of
gta_sa.exe 1.0 US (SHA-256 above) differs from upstream.

The rest of the audio code, the audio hardware layer and the time cycle were rewritten from the
executable (ADRs 0141, 0142). The table below names the upstream files they and the speech port used
as a map of names only.

| File | SHA-256 |
| --- | --- |
| Audio/AEAudioUtility.cpp | `acdc9578fcb1d766e9f8091ab312a0d522ebad4e8549a02c86efffb0dc156149` |
| Audio/Data/SoundAttenuationTable.h | `972d68f1b668455608acdd90e519dc8c897e6cafd69f1fa4a7ad6684e7fa9dd8` |
| Audio/Loaders/AEMP3BankLoader.cpp | `6ba297e09b02456764c40417b9b363391fc5db95a43b6203b871da0a1e087351` |
| Audio/Loaders/AEBankLoader.h | `4e27c4cd64afee1cdf4dc745da018e47ed949edc186e83dcda31a972cd193aa8` |
| Audio/Config/RadioStreamsPC.h | `b77ac0e0b97d5c6ed9db945406ea2aa21d8d28909b648b77595e570525c56575` |
| Frontend/MenuManager_Input.cpp | `2b8a1b1b1500d2494f59d70ebe65bfb810adb972035110f841354fdd803b57b1` |
| Audio/Entities/AEPedSpeechAudioEntity.cpp | `aca6494d025dd9eeca180f6a261afdd397d49b348ecf2035a6d7b3151b4139be` |
| Audio/Entities/AEPedSpeechAudioEntity.h | `83f9b4c186442f13424971d7eeee3accbf3b9219f08df6b15a6131d5c41f0ac4` |
| Audio/Entities/PedSpeechAudioEntityLUTs.inc.h | `f52b2e12afe87a0c87244a02ae71be385e86513fe479d1b288b0df2c8ddb457d` |
| Audio/Entities/AEWeatherAudioEntity.cpp | `0cb471f9bc927c08417ce1369b3c1c90ee5eadf3dcc4951d82e5cdd0ce0bdff2` |
| Audio/Enums/PedSpeechContexts.h | `d1aa13a5895ddf44b7b9b3d5eea44b006a25ce478f90cbdcd540c48a5afbb233` |
| Audio/Enums/PedSpeechVoices.h | `d58167c88b775309021627cbe355bb1e666a82da41ddcd4e8c9fc127a3495c10` |
| ControllerConfigManager.cpp | `1b3d3e875e977c8934e138e7896143e4a65c81f361aa188f037beaa10efb863e` |
| Tasks/TaskTypes/TaskComplexInAirAndLand.cpp | `173fcb7178d554220ce9d93a2b17177bfeef83fc6d022266d0c8e23c8994db68` |
| Tasks/TaskTypes/TaskSimpleSwim.cpp | `5d63d5454f8a7b8fe36fd95ab7d669001cf75edab5dd33613e86a3d47e09a6f3` |
| Tasks/TaskTypes/TaskSimpleClimb.cpp | `3e70504b7b9a7a02b47b3038b3621340e4fdd4e242ef2bb62ae58611a60234fb` |
| Tasks/TaskTypes/TaskSimpleInAir.cpp | `8df466e0a02768c7d6b4fbf8141a9e07a86d2176e225c574983d9c58664c3085` |

The sound distance attenuation table (upstream's `SoundAttenuationTable.h`, the executable's
0x8AC270), the radio track tables and the vehicle audio settings are read from the player's own
executable when the game starts (`ExeTables.h`); the repository holds none of them. They are the
executable's (track id ranges at 0x8C8B88..0x8CB280, talk show lengths at 0x8CAD50 and
tVehicleAudioSettings at 0x860AF0); the radio arrays that `RadioStreamsPC.h` also lists are equal to
it. They are ids and parameters, not audio; no game audio is stored in the repository.

`AudioSpeech.*` (CAEPedSpeechAudioEntity for the player and pain voices) and `AudioWeather.*`
(CAEWeatherAudioEntity) are ported from the disassembly of the executable above; the gta-reversed
files in the table served as a map of names and addresses. `AudioSpeech.cpp` reads its tables from
the player's executable when the game starts (`ExeTables.h`): the global speech context lookup
(0x8C6A68), the player and pain sound ranges (0x8BBEF8, 0x8C64B8), their voice banks (0x8BBED0,
0x8C64AC) and the contexts IsGlobalContextImportantForInterupting (0x4E4600) accepts. They are sound
ids and repeat times, not audio. The PC key defaults of the radio buttons follow
ControllerConfigManager.cpp.

## Vehicle recordings (VehicleRecording, VehicleRecordingScript)

`Source/SaGameCore/{Public,Private}/VehicleRecording*` port CVehicleRecording from the gta_sa.exe 1.0 US
disassembly (SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`); its protected
functions (StartPlaybackRecordedCar, Load, RegisterRecordingFile, Pause/Unpause, the streaming calls)
are checked by running them in Unicorn (`tools/prepare_vehicle_recording_oracle.py`). gta-reversed
revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` served as a map of names and addresses; no
upstream code was copied. docs/notes/vehicle-recording.ru.md lists
where upstream differs from the executable.

| Source | SHA-256 |
| --- | --- |
| VehicleRecording.cpp | `368f2e5fcae95b2e8d33802968852a9155f8ab782766bccac3e32266f2da179b` |
| VehicleRecording.h | `54cd303e7b652b7217f6c3927d6fe498175b69c420a5269d57f384f6d98fdab6` |
| Enums/eScriptCommands.h | `2c81fd88df8d90809431ad35b8fce470d5ed360ba52a441b57425eeb47021300` |
| Entity/Vehicle/Automobile.cpp | `0c3283afecf3cb20d9ba62c0c16b2da0869a5e5820d5087146441fbe6aa1d8db` |
| CarAI.cpp | `423953f03b3d0b4a725c6674d74c8da293558eac5d8be4af211afa8bf2ae21f7` |

## Boats (BoatPhysics)

`Source/SaGameCore/Private/BoatPhysics.cpp`, the boat parts of `VehiclePhysics.h` and
`VehiclePhysicsCollision.cpp`, `tools/prepare_boat_oracle.py` and the boat loading of
`Source/SaUnreal/Private/{SaVehicle.cpp,SaVehicleContent.cpp,SaBootstrapVehicle.cpp}` port
CBoat::ProcessControl (0x6F1770, the physics part), CBoat::ProcessControlInputs (0x6F0A10),
CVehicle::ProcessBoatControl (0x6DBCE0), CVehicle::ApplyBoatWaterResistance (0x6D2740),
cBuoyancy::ProcessBuoyancyBoat with PreCalcSetup, FindWaterLevelNorm and
SimpleSumBuoyancyData (0x6C3030, 0x6C2B90, 0x6C28C0, 0x6C2970), CPhysical::ProcessEntityCollision
(0x546D00) and the boat friction of CPhysical::ProcessCollisionSectorList (0x54CB12, 0x54CB5B)
from the gta_sa.exe 1.0 US disassembly (SHA-256 `237dcd1b…e059`), with gta-reversed
(`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`) as the map of names and layouts; no upstream code
was copied. The boat volume tables (0x8D32CC..0x8D335C) and CPlane's propeller constants
(0x8D33CC..0x8D33D8) are data the executable holds.
Details: docs/notes/vehicles-other.ru.md.

| Source | SHA-256 |
| --- | --- |
| Entity/Vehicle/Boat.cpp | `11f5f7890ef1b625ef3a6475e19eb6b8b849b70a32e239a3bf4b1524919988ba` |
| Entity/Vehicle/Vehicle.cpp | `9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042` |
| Buoyancy.cpp | `cade74af90d740e6dac6d6a24681f1d90ffa6489e691480450183be86e2fbd3a` |
| Entity/Physical.cpp | `3ff74ab732209bbb865adc36b4fafc156603fa27c9428aecd04bf968986fb704` |


## Traffic drivers and passengers (TrafficOccupants)

`Source/SaGameCore/{Public,Private}/TrafficOccupants*`, `TrafficOccupantModels.cpp` and
the traffic occupant integration in SaUnreal port selection and initial automobile seating
from gta_sa.exe 1.0 US disassembly (SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`).
Names/layouts were consulted in gta-reversed revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c`. No original models, animations or oracle fixtures are distributed.

Addresses: GenerateOneRandomCar 0x430050 (civilian crew call 0x431ED1),
SetUpDriverAndPassengersForVehicle 0x4217C0, SetUpDriver/Passenger 0x6D1A50/0x6D1AA0,
ChooseCivilianOccupationForVehicle 0x613260, AddPedInCar 0x613A00,
FindSpecificDriverModelForCar/LoadSpecificDriverModelsForCar 0x611900/0x6117F0,
GetDefaultCabDriverModel 0x407D50, ComputeTargetDoor 0x64F190, MaximumPassengers
0x4C89B0, SetPedPositionInCar 0x5DF910, AddInCarAnim 0x64F720, StopNonPartialAnims 0x5DED10.

Differences from upstream: 0x613260 has **five** reference passes including the
any-reference pass and enforces mustBeMale; upstream uses k<4 and omits that filter.
At 0x613A00 the special-driver lookup also runs for passengers (affecting RNG),
and explicit medic/fire/gang factory types survive a negative-model fallback to 7;
upstream resolves the final type from model metadata and skips passenger lookup.
Cop constructor arguments are retained separately from resolved model IDs.
At 0x64F720 the boat SitInBoat test is inverted in upstream (exe: set -> CAR_sit,
clear -> DRIVE_BOAT). See docs/notes/traffic-drivers.ru.md for the declared CPed
factory/task oracle boundary and features not ported.

| Map-of-names source | SHA-256 |
| --- | --- |
| Population.cpp | `3b139d2c23810d3356dee85626f0700b1ce431b24729e9ec0d91e1b9cd133383` |
| Population.h | `49a7b66162734ff4480da6f02bfa09b2c7b34034a4b27382258bf301e482a711` |
| CarCtrl.cpp | `1a0aef54451e4fbd48a21500d1a8c89e8d2fae89492a01d6ff3dcf358e3886dc` |
| CarCtrl.h | `86b87ecba1290da82af8ed81d34e3528925e25fade3ffd961483e679f3391d6b` |
| Entity/Vehicle/Vehicle.cpp | `9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |
| Entity/Ped/CopPed.cpp | `0247b381342dbd6c89596c2aa66337c40c872b1b07c5df38a02509c7202006a8` |
| CarEnterExit.cpp | `50d859ece212614ece0a4e09892cbc4dcd24e0709bb1a0ab978c6e4794ecdabc` |
| Models/VehicleModelInfo.cpp | `6a81a2c8c78ebef9848853ab299043ef68708ff0853ed703bc90502193053b60` |
| Streaming.cpp | `1046cb54fff2a5d863a12951b2d16b04c619a388b703a90213e3752d78b391f0` |


## Bike rider animation and BMX controls

BikeRiderAnims, BmxDrivingAnims, BikeHands, BmxPlayerRider and the SaUnreal rider
integration were reconstructed from gta_sa.exe 1.0 US disassembly (SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`).
gta-reversed revision `afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` supplied names
and layouts. No original
assets or generated comparison fixtures are distributed or assigned a new license.

Addresses: ProcessRiderAnims 0x6B7280, BMX ProcessDrivingAnims 0x6BFB50,
FixHandsToBars 0x6B7F90, ride-group constructor fragments
0x6BF4B5..0x6BF4C7 / 0x6BF87C..0x6BF896, driver seat
0x5DF98B..0x5DF9E4, GetCorrectedWorldDoorPosition 0x6BF230,
vehicle animation group selection 0x6E3B00, GetAccelerateJustDown 0x540440,
getin/getout StartAnim 0x64B2D0/0x64BDE0, RemoveCarSitAnim 0x64F680.
Existing sprint/energy 0x60A610/0x60A820/0x60A550 and LaunchBunnyHopCB 0x6C0390
are connected through their portable APIs.

The principal rider functions are upstream stubs. Upstream CBike's wrapper
0x6BF400 skips the offscreen player; exe 0x6BF400..0x6BF40D skips an offscreen
non-player. The port follows exe. FixHandsToBars reads BIKE_CHASSIS node 1,
not the handlebars. The corrected-door query preserves exe's bounding-box
max.z minus max.x (0x6BF2AE..0x6BF2C0), and crank phase preserves the sign of
zero from FSUBR. The legacy VehiclePadInput.sprint name denotes the BMX
exhausted-pedalling GetAccelerateJustDown input (0x540440), not GetSprint.
Details, oracle boundaries and remaining host tasks: docs/notes/bikes.ru.md.

| Map-of-names source (source/game_sa/) | SHA-256 |
| --- | --- |
| Entity/Vehicle/Bike.cpp | `548db297ab4a0a6df5eafb192969786a96d6b1eacc1632f9fe1963d573d1478c` |
| Entity/Vehicle/Bike.h | `ee00eb273e45b9ade6fe65c550ab274bce1da133c14418033bab001be13c840d` |
| Entity/Vehicle/Bmx.cpp | `e1811bd3601241db716f11d8113775aaaf176000bc05462d2a9c2ecbe0b73bc5` |
| Entity/Vehicle/Bmx.h | `973ebb137609ea14fe271b3af789489f1c5889ee4ffe7510738770e9d29d6f7a` |
| Entity/Ped/Ped.cpp | `516dbaf4023c127357d708aad0caaf19c1c85cb6a7c8bd9e1a202f8a3e7ec604` |
| RideAnimData.h | `8f124d85e94f07bd17ebe09c2446bbbebbb46521bcaba89c5c1db0b6b45e5ecf` |
| VehicleAnimGroupData.cpp | `837cd1598ce22d4fe6051820c97ec8b408a5cf79a4af1dede38a3fb33f3c3e3a` |
| Pad.cpp | `d8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9` |
| ControllerConfigManager.cpp | `1b3d3e875e977c8934e138e7896143e4a65c81f361aa188f037beaa10efb863e` |
| CarEnterExit.cpp | `50d859ece212614ece0a4e09892cbc4dcd24e0709bb1a0ab978c6e4794ecdabc` |
| Tasks/TaskTypes/TaskSimpleCarGetIn.cpp | `5e7f6f666b0070c7b802a0758278021173a7e71426e2b9313ff74b1ca6e078a3` |
| Tasks/TaskTypes/TaskSimpleCarGetOut.cpp | `76755024c55cae7d840e08607a6e96b923e8b4edd05f5db6fe5621e73a7bb801` |
| Tasks/TaskTypes/TaskComplexEnterCar.cpp | `7995bc99420383810e12ba812384650036bfb78b52593b9abc647953fc063a61` |
| Tasks/TaskTypes/TaskUtilityLineUpPedWithCar.cpp | `74c69754da5d537d8a71dd0a818adc82ddb76707861b68d00987e279be3d08d9` |
| Models/VehicleModelInfo.cpp | `6a81a2c8c78ebef9848853ab299043ef68708ff0853ed703bc90502193053b60` |


## Helicopter player flight and rotors

HeliPhysics, HeliFlyingControl and VehiclePhysicsHeli reconstruct gta_sa.exe 1.0 US
instructions (SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`).
gta-reversed revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` supplies names and layouts.
No original assets or generated oracle fixtures are distributed.

Addresses: CHeli constructor 0x6C4190, ProcessControlInputs 0x6C4830
(keyboard fragment), ProcessFlyingCarStuff 0x6C4E60 (rotor and normal-flight
selection), PreRender 0x6C5420 (angles at 0x6C5605), ProcessControl 0x6C7050
(shared automobile path), CVehicle::FlyingControl 0x6D85F0 (flight model 6),
HeightAboveCeiling 0x6D2600. The CHeli upstream functions are native-call stubs;
no new discrepancy with a reversed CHeli algorithm can be claimed.

FlyingControl follows executable instruction ordering for vector products,
x87 PC=24 intermediates, SSE2-enabled CRT power/trigonometry and negative tail
angle wrapping. These details are checked against executable instructions,
not inferred from equivalence of upstream C++ expressions. Full CHeli lifecycle,
AI, weapons, blade/world contacts and special amphibious models are not ported.
Scope, explicit host presentation differences and remaining checks:
`docs/notes/heli.ru.md`.

| Map-of-names source | SHA-256 |
| --- | --- |
| Entity/Vehicle/Heli.cpp | `98b87443a388ffd5304ad7a43fc26d9f33f350fd337da32b8960e6a1b6937eaa` |
| Entity/Vehicle/Heli.h | `fa65cd1d588f214a1b17f220cde51719e51db688021c9f89ac3e43d4b9a99a34` |
| Entity/Vehicle/Vehicle.cpp | `9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042` |
| Entity/Vehicle/Automobile.cpp | `0c3283afecf3cb20d9ba62c0c16b2da0869a5e5820d5087146441fbe6aa1d8db` |
| Pad.cpp | `d8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9` |


## Ordinary player plane flight

PlanePhysics, PlaneFlyingControl and PlanePhysicsWorld reconstruct the reviewed
1.0 US executable instructions, SHA-256
`237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`.
FlyingResistance contains the unchanged common tail extracted from
HeliFlyingControl.
No new license is assigned to third-party material. No game assets or generated
fixtures are distributed. gta-reversed revision
`afbc26d70675b9138b740b857ffdcaeaa7c5ca7c` was consulted for names/layouts;
its CPlane control/flight/PreRender functions are native-call stubs.
Executable addresses, verified coverage and explicit presentation differences
are documented in `docs/notes/planes.ru.md`.

| Map-of-names source | SHA-256 |
| --- | --- |
| Entity/Vehicle/Plane.cpp | `073ba1b91de21d33394f2ab8d90d7e1327175bc8875362208c6244e628a2808d` |
| Entity/Vehicle/Plane.h | `25bf96cd2a57dba2aceb390ea54a892017c20d926f931f967f6e04bd4b96b33b` |
| Entity/Vehicle/Vehicle.cpp | `9253b75e3709bd13fa245ff3f249d837f2b9faa15cdc808d06dc00cbd0fbd042` |
| Entity/Vehicle/Automobile.cpp | `0c3283afecf3cb20d9ba62c0c16b2da0869a5e5820d5087146441fbe6aa1d8db` |
| Pad.cpp | `d8e5c02e9c9b787cbdb96a15aadc8a200495385887e56635f07adbfb2901a1d9` |
| Models/VehicleModelInfo.h | `f2a69806c67e6041a22aabbc1da1fc631172ab8781a01e81a8a64daea392be9f` |

## Camera transition between modes

CameraTransition reconstructs the reviewed 1.0 US executable instructions,
SHA-256 `237dcd1b36cb3b552f8b9968fd3e6478c6b6f724a71bd4f70df409ed2ef0e059`:
CCamera::StartTransition 0x515200, the transition part of CCamera::Process
0x52B8A8..0x52C5EA, CCamera::StoreValuesDuringInterPol 0x50C290,
CCam::KeepTrackOfTheSpeed 0x509DF0, the end of CCam::Process
0x527D0D..0x527DB4 and CCam::Init 0x50E490. Field names follow gta-reversed (a map only). No new license is
assigned to third-party material. No game assets or generated fixtures are
distributed. gta-reversed revision
`943c2a37cf964afccaa5ff1e5db4d75c17043bcb` was consulted for names; its
CCamera::Process is a native-call stub. Executable addresses, verified
coverage and what is left out are documented in
`docs/notes/camera-transition.ru.md`.

| Map-of-names source | SHA-256 |
| --- | --- |
| Camera.cpp | `bf288196f8c432dc10d48e93325fdd6225ea4b243dade012162088096f185f2e` |
| Camera.h | `8c293033729017d6853f1ec240895b1266b64e986ebbf2152de02927be8992a2` |
| Cam.cpp | `2df8f5b892109c4f71173b09558877dbdc79ef0ec6cf3fb15bbfcce9962a214d` |
| Cam.h | `515476edf31e6f1edff188a23a45e185aec5cbeb0eed931c69c7c1e75ae0f928` |

## Resource System converter (`converter/`)

`converter/` is the source of Resource System v0.10.2 (`ResourceConverter.exe`, the
`ResourceSystem.asi` plugin, its tests and Blender add-on), imported without history from
https://github.com/sonochiwa/sa-resource-system at commit
`335eb54c011b56078f96e5753e47cf9b9156e00b` (tag v0.10.2) on 2026-12-01. It keeps its own
license, `converter/LICENSE` (MIT, the project owner's); the Blender add-on carries
`converter/extras/blender/resource_system/LICENSE`. Its agent rules and GitHub workflows were left
out (`converter/docs/architecture.md` keeps the layout rules).

It vendors third-party code under `converter/vendor/`, each with its upstream license file. The
converter did not record upstream commits; the version is the one the code states, and the git
tree id identifies the exact files as imported (`git rev-parse 335eb54c:vendor/<name>` in the
converter's repository).

| Library | Upstream | Version | Tree id at 335eb54c | License |
| --- | --- | --- | --- | --- |
| cgltf (`cgltf.h`, `cgltf_write.h`) | https://github.com/jkuhlmann/cgltf | 1.15 | `b18e45db3d9f8f820afa3a9edc3971e6e37162ad` | MIT, `vendor/cgltf/LICENSE` |
| librw (subset of `src/`, `rw.h`) | https://github.com/aap/librw | not stated | `9f2a95987e2479ae80a357665fc87dcaa4d11194` | MIT, `vendor/librw/LICENSE` |
| MinHook | https://github.com/TsudaKageyu/minhook | not stated | `67e3a55b0ea81222236a51dd699ebf2649f95033` | BSD 2-Clause, `vendor/minhook/LICENSE.txt` |
| miniz | https://github.com/richgel999/miniz | `MZ_VERSION` 11.3.1 | `2b1492bc15c36c14d6eee4c020e6c7b6cd49c5f0` | MIT, `vendor/miniz/LICENSE` |
| stb_image | https://github.com/nothings/stb | v2.30 | `d8c5717cf6b68ebe252cc24564ee1bb72f3bb367` | MIT or public domain, `vendor/stb/LICENSE` |

No game file is in `converter/`: `references/` of the converter's repository is ignored there and
was not imported; `extras/examples/box/objects/rs_example_box.glb` is an original model written
by `extras/examples/create_box.py`.
