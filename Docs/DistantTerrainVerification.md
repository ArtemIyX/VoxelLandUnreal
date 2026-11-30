# Distant terrain verification

## Pre-change 3 km reference

Captured from plugin revision `2e4a8c0` using UE 5.7.4 (CL 51494982), Windows 11 25H2, Ryzen 9 9950X3D and RTX 5080 (driver 617.14). DX12, 1920 × 1080 windowed, existing project scalability. Use the same engine, project settings, map, resolution and command line for comparisons.

The mixed fixture is the shipped Outdoor Lighting map with its authored `WC_OutdoorLighting` seed and Mountain Grass Patches graph. The uniform fixture copies that map and world config, keeps the same height source, lighting, AO, and palette, and clears the material graph and setup rules. It renders the palette's slot 0 throughout via the same pre-change terrain shader.

The camera starts at (-3100, -2100, 2600) cm, follows the demo's 2.21 km outward-and-return flight and holds five seconds at the checkpoints. The clipmap uses a 300000 cm request radius, LOD 0–5 and a 512-leaf cap. All four runs settled at departure and return without timing out, reached a measured edge of 299700 cm and completed without a clipmap error. All sampled revisions had drawables at all six LODs.

| Run | All six LODs | Departure settle | Return settle |
|---|---:|---:|---:|
| Mixed reference | 45 / 45 | 2.36 s | 1.34 s |
| Uniform reference | 45 / 45 | 2.24 s | 1.35 s |
| Mixed repeat | 45 / 45 | 2.19 s | 0.64 s |
| Uniform repeat | 44 / 44 | 2.24 s | 1.27 s |

Original traces retain launch and startup. They do not establish a clean-cache startup benchmark. The separate repeat launches keep machine caches warm and begin with a new terrain world. The 61-second steady-flight window starts three seconds after the first `VoxelLand_CollectFlightCoverage` scope. Frame intervals come from successive game ticks, CPU timings from game and render root scopes, and GPU timings from the DX12 graphics queue.

| Repeat | Frame p50 / p95 / p99 | Game thread p50 / p95 / p99 | Render thread p50 / p95 / p99 | GPU p50 / p95 / p99 | GPU BasePass p50 / p95 / p99 |
|---|---:|---:|---:|---:|---:|
| Mixed | 2.281 / 3.089 / 3.491 ms | 2.281 / 3.088 / 3.491 ms | 2.276 / 3.080 / 3.485 ms | 2.293 / 2.931 / 3.268 ms | 0.203 / 0.300 / 0.598 ms |
| Uniform | 2.272 / 3.056 / 3.450 ms | 2.272 / 3.055 / 3.450 ms | 2.265 / 3.047 / 3.429 ms | 2.285 / 2.920 / 3.215 ms | 0.209 / 0.301 / 0.598 ms |

In the original captures, the longest measured game ticks were 14.748 ms mixed and 13.913 ms uniform. `ConditionalCollectGarbage` accounted for 13.667 and 12.889 ms of those ticks. Render-thread waits overlapped collection. The original mixed spike had 0.017 ms in the clipmap actor tick. The uniform spike included terrain resource setup calls on the render thread, the longest of which was 0.176 ms in the exported window. Repeat max game ticks were 13.340 ms mixed and 16.879 ms uniform. This records the observed waits and scopes rather than attributing the engine's garbage collection costs to one system.

The four captures and Insights response files/exports are under `%TEMP%/VoxelLand-M17-Baseline` with stems `mixed-reference`, `uniform-reference`, `mixed-warm`, and `uniform-warm`. Foreground drawable counts by LOD are in the logs. They are distinct from actual RHI draw calls. The trace counter exports for RHI draws, upload size, dedicated bytes and terrain mesh bytes contained no samples. BasePass timing covers the whole scene. Terrain-only RHI draw, upload, and residency measurements need explicit instrumentation before claiming deltas for those metrics.

## Reproduce

Build `VoxelLandExampleEditor` Win64 Development. For the uniform sibling, use the editor to save a copy of `/VoxelLand/Examples/OutdoorLighting/OutdoorLighting` under `/Game/__M17Profile/Uniform`. Duplicate its World Config and Material Setup into the same temporary folder. Clear **Material Graph** on the copied config and **Rules** on the copied setup. Assign the copied setup to the copied config and assign that config to the copied map's clipmap demo actor. Retain the existing palette reference and all geometry settings. Keep the temporary assets out of source control.

Run each map separately. Leave the game renderer active and close the game window after `ClipmapFlight complete` so the trace flushes. Example for the mixed repeat:

```powershell
& "$Engine/Engine/Binaries/Win64/UnrealEditor.exe" $Project /VoxelLand/Examples/OutdoorLighting/OutdoorLighting -game -d3d12 -unattended -nop4 -nosplash -nosound -windowed -ResX=1920 -ResY=1080 -VoxelLandClipmapFlight -VoxelLandClipmapFlightRadiusCm=300000 -VoxelLandClipmapFlightLeaves=512 -VoxelLandClipmapFlightHold=5 '-trace=cpu,frame,gpu,bookmark,counters,stats' '-ExecCmds=stat unit' "-tracefile=$Trace" "-abslog=$Log"
```

The original captures omit `stats` and `-ExecCmds`. Use the repeat command for subsequent material and horizon comparisons. In an Insights response file use `TimingInsights.ExportTimingEvents <csv> -columns=ThreadName,TimerName,StartTime,EndTime,Duration,Depth -timers=FEngineLoop::Tick,Frame,BasePass,VoxelLand_CollectFlightCoverage,VoxelLand_StageM7VisualRevision,VoxelLand_BuildHeightClipmapRevision,VoxelLand_SwapClipmapRegions,VoxelLand_Publish`. Export `TimingInsights.ExportThreads <csv>` to identify the actual GPU track. Re-export the worst game tick range with all timers to identify dominant scopes.

```powershell
& "$Engine/Engine/Binaries/Win64/UnrealInsights.exe" "-OpenTraceFile=$Trace" "-ABSLOG=$InsightsLog" -NoUI -AutoQuit "-ExecOnAnalysisCompleteCmd=@=$ResponseFile"
```

## Material prerequisites

- `83758b3` introduced the 128-slot indexed palette. The editor material suite passed 24 cases on DX12 and 24 on NullRHI, with real-render checks exercised on DX12. A versioned Win64 cook passed the cooked package assertions for 100, 128, and legacy palette layouts. The 128-slot 64 × 64 fixture retained all seven mips in each array and 2,107,392 bytes across the three compressed arrays. Its RGBA32F lookup adds 4,096 bytes. Packaged DX12 runs rendered slots 99 and 127 with their distinct tints and texture periods.
- `df19ecf` added the single-surface variant. The editor build, 27 DX12 material cases, 27 NullRHI material cases and versioned cooked probe passed. The DX12 parity test exercises separate single and blend bindings and compares near/far base color and transition normals. Packaged Win64 Development runs of the slot 127 fixture published terrain using the default variant selection and the forced blend setting. Neither run emitted a shader compilation or missing shader-map diagnostic. The package reload probe checks both master references.

The indexed flight fixtures retain the original seed (1234), geometry, lighting, AO, surface sources, settings and route. Rebake a copy of the Grass Patches palette under `/Game/__M17Profile/` with `VoxelLand.Materials.BakeProfilePalette` and `-VoxelLandBakeProfilePalette=<exact object path>`. Point the copied mixed and uniform material setups at that palette. Start the uniform flight once with default variant selection and once with `-ExecCmds="stat unit,voxel.Material.SingleSurface 0"`. The setting is read before material binding. Capture a mixed flight with default selection as a regression check.

### Final baseline before the horizon

The runs below use the repeat command, the same 61-second measurement window and the indexed fixture from `df19ecf`. Each flight reached 2.997 km with all six foreground LODs in every sampled published revision. Both endpoints settled without timeout.

| Indexed fixture | All six LODs | Frame p50 / p95 / p99 | Game thread p50 / p95 / p99 | Render thread p50 / p95 / p99 | GPU p50 / p95 / p99 | BasePass p50 / p95 / p99 |
|---|---:|---:|---:|---:|---:|---:|
| Uniform, blend forced | 45 / 45 | 2.136 / 2.847 / 3.214 ms | 2.136 / 2.846 / 3.210 ms | 2.130 / 2.838 / 3.211 ms | 2.152 / 2.711 / 3.012 ms | 0.093 / 0.132 / 0.150 ms |
| Uniform, single enabled | 44 / 44 | 2.125 / 2.837 / 3.191 ms | 2.125 / 2.836 / 3.191 ms | 2.120 / 2.828 / 3.184 ms | 2.147 / 2.711 / 3.011 ms | 0.084 / 0.128 / 0.152 ms |
| Mixed, single enabled | 46 / 46 | 2.147 / 2.852 / 3.218 ms | 2.147 / 2.852 / 3.218 ms | 2.140 / 2.845 / 3.212 ms | 2.160 / 2.736 / 3.053 ms | 0.084 / 0.128 / 0.150 ms |

The one-layer path reduced the uniform scene's median BasePass by 0.009 ms in this pair. Whole-frame GPU p95 was identical, so the run does not establish a material frame-time saving. The uniform selection scope had 10,135 samples at 0.007 ms p95 per invocation. The forced-blend trace had no selection scope. Trace and export stems are `uniform-indexed-blend`, `uniform-indexed-single`, and `mixed-indexed-single` in the baseline folder.

Use the indexed mixed and uniform-on rows as the reference for the horizon. Start with no foreground coverage loss, at most 0.5 ms added game/render p99 and 0.75 ms added GPU p99 on this fixture. Give the distant queue its own initial caps of two worker jobs, 64 MiB CPU residency/working budget, 32 MiB GPU pages, and 1 MiB renderer upload per frame. Tune these caps against observed resource use and coverage. The frame targets are fixture budgets pending horizon measurement.

## Distant terrain in Play

Enable **Enable M17 Distant Terrain** under **VoxelLand → Distant Terrain** on a Height world actor or a Clipmap Demo actor before initialization. **M17 Distant Radius Cm** defaults to 900,000 cm. The default is three rings. Four rings are available. The outer radius must exceed the foreground radius and can be at most 1,600,000 cm. Ring coverage is snapped outward in XY. A finite source stops at its completed grid bounds. The fade band defaults to 7,500 cm.

Finite worlds use their completed height grid, including erosion. Eligibility requires the foreground surface to be represented by that grid. Finite height detail, overhang displacement, or post-grid overlays that change the represented surface can make a world ineligible. Infinite worlds use the same admitted local Height source as the foreground clipmap. Direct Density, dedicated servers, NullRHI, and the editor asset preview allocate no distant render resources.

Use the supplied masked horizon master. Rebake existing indexed palettes to get the masked foreground variants and baked macro colors. Legacy foreground materials can keep their original opacity. The horizon retains backing in that case.

- `voxel.Distant.Debug 1` draws tile bounds by ring. White bounds indicate staged tiles.
- `voxel.Distant.Debug 2` plots the published coverage grid. Green is foreground, yellow is potential overlap, cyan is distant coverage, and red is unproved.
- In a development flight use `-VoxelLandDistantTerrain` to enable the horizon without saving the demo map. `-VoxelLandClipmapFlightScreenshot=2` requests a viewport screenshot at checkpoint 2. Use `-VoxelLandClipmapFlightHeightOffsetCm=16500` to keep the fixed flight camera above the finite eroded fixture.

### Conservative handoff

The coverage worker rasterizes actual drawable foreground triangles. The upload contains an outward-rounded height interval spanning those draws and the ready distant tiles. Before either surface uses the fade, the pixel shader requires the ray through that interval to stay inside one cell proved drawable on both layers. It then uses one screen-space threshold for both draws. Grazing, orthographic, and other unproved rays retain both depth-tested surfaces. Shadow passes retain the foreground caster. The distant surface has a 50 cm presentation inset.

The renderer keeps whole distant pages available behind potentially unproved rays. During development, projected XY culling alone exposed stippling through the horizon in a grazing finite view. The shipped handoff uses the view-ray proof for pixel rejection. The 50 cm offset addresses quantization and overlapping depth at comparable geometry. A coarse surface can still fill finer valleys where projected depth cannot safely select a single layer.

The scheduler admits one tile worker plus one coverage worker. Tile cache and in-flight reserve share a 64 MiB budget, with a separate 32 MiB GPU page budget. Per frame, stage at most two tile pages within 256 KiB. The 440 × 441 coverage texture contributes 776,160 bytes at full upload, keeping the combined limit below 1 MiB.

### Flight evidence

Run the mixed and uniform indexed maps with the baseline command and add `-VoxelLandDistantTerrain`. For the finite fixture, duplicate the mixed map and World Config, select **Finite**, set the XY origin to −819,200 cm on each axis, use 256 × 256 cells at 6,400 cm, and enable global erosion with 4,096 droplets, 64 maximum steps, and eight thermal iterations. Run that fixture at the camera height offset above. The higher finite camera selects LOD 5 in this route and gives a view of the bounded horizon.

| Flight | Foreground revisions with LOD 0–5 | Foreground edge | Horizon pages, peak | Profile or screenshot stem |
|---|---:|---:|---:|---|
| Infinite mixed, horizon off | 37 / 37 | 2.997 km | 0 | `horizon-final-off` |
| Infinite mixed, horizon on | 36 / 36 | 2.997 km | 210 | `horizon-verified-infinite` |
| Infinite uniform, horizon on | 44 / 44 | 2.997 km | 210 | `horizon-verified-uniform` |
| Finite eroded, horizon on | 26 revisions at LOD 5 | 2.997 km | 172 | `horizon-verified-finite` |

Each flight returned and settled both endpoints without a timeout. Every sampled horizon-on infinite revision reached four cardinal probes 8.55 km from the view, measured at 95% of the configured 9 km radius. The finite path stops at the authored grid edge. The scene images in `%TEMP%/VoxelLand-M17-Baseline` use the same stems with `.png`. They show the mixed relief at departure, a grazing view toward the finite edge, and the uniform fixture at checkpoint 5. Finite and infinite tile tests verify deterministic shared samples and keep height decoding within its half-step error bound.

### Build, automation and package

- The UE 5.7 Win64 Development editor build passed. The D3D12 Horizon and Materials filters passed 29 cases. The NullRHI DistantTerrain, M17.Distant and M7 filters passed 17 cases, including a real asynchronous stream transaction with a gated sink and an existing test that exercises finite out-of-domain admission.
- The editor-hosted NullRHI run loaded the infinite map with the horizon requested and exited normally. Its Insights export found zero distant jobs, stage, upload or publish scopes.
- UAT `BuildCookRun` built and staged both maps with `-platform=Win64 -clientconfig=Development -build -cook -stage -pak -archive -VersionCookedContent`. Map arguments were `-map=/Game/__M17Profile/MixedIndexed+/Game/__M17Profile/FiniteEroded`. The IoStore index includes both maps and the default horizon master. Launch the archived Win64 executable with each map, `-d3d12 -VoxelLandDistantTerrain -VoxelLandClipmapFlight -seconds=18`. The infinite client published 192 horizon pages, preserved LOD 0–5, and reached all four probes. The finite client published 172 pages. Both installed a coverage mask and exited successfully. Package and game log stems are `m17-horizon-versioned`, `m17-cooked-versioned-infinite`, and `m17-cooked-versioned-finite`.

### Capture-free Insights comparison

The same mixed fixture was replayed at 1920 × 1080 windowed with D3D12 and LOD 0–5. The flight capture option was disabled in both measured runs. The comparison uses the same 61-second window starting three seconds after the first coverage sample.

| Mixed flight | Frame p50 / p95 / p99 | Game thread p50 / p95 / p99 | Render thread p50 / p95 / p99 | GPU p50 / p95 / p99 | BasePass p50 / p95 / p99 |
|---|---:|---:|---:|---:|---:|
| Horizon off | 2.330 / 3.037 / 3.397 ms | 2.330 / 3.037 / 3.396 ms | 2.323 / 3.027 / 3.382 ms | 2.326 / 2.904 / 3.186 ms | 0.091 / 0.134 / 0.152 ms |
| Horizon on | 2.398 / 3.124 / 3.495 ms | 2.398 / 3.123 / 3.495 ms | 2.392 / 3.116 / 3.490 ms | 2.408 / 2.994 / 3.314 ms | 0.118 / 0.165 / 0.195 ms |

Game-thread p99 rose by 0.099 ms, render-thread p99 by 0.108 ms and GPU p99 by 0.128 ms. The final enabled run also met the fixture tolerances against the earlier indexed mixed baseline. It returned without a timeout, with all six foreground LODs and all four distant probes in all 37 sampled revisions.

The longest game tick in the clean enabled run was 15.931 ms. `ConditionalCollectGarbage` occupied 14.759 ms. The 71.272 ms outlier in the disabled run was dominated by two game-thread task waits. In the enabled run, render staging took 0.267 ms p95 per call, publication 0.056 ms p95 and mask upload 0.116 ms p95. The asynchronous mask worker took 84.263 ms p95. The snapshot stays conservative until that worker finishes. The screenshot replay's 423.672 ms outlier included 128.071 ms of image compression and shader waits inside viewport drawing. Screenshot flights serve as visual evidence.

| Horizon measurement | Infinite mixed | Finite eroded |
|---|---:|---:|
| Published pages, peak | 210 | 172 |
| CPU cache bytes, peak | 8,529,600 | 7,019,144 |
| GPU page payload bytes, peak | 1,927,680 | 1,582,776 |
| Largest mask transfer | 776,160 bytes | 776,160 bytes |

Page payload counts cover tile textures plus overlap during staging and retirement. Shared grid resources and general GPU allocations are outside that counter. Scene RHI draw, total upload and dedicated-allocation exports had no samples, so the comparison uses published page counts and measured terrain payload bytes. The main comparison stems are `horizon-final-off` and `horizon-clean-infinite`. Add the `VoxelLand/Distant/*` and `VoxelLand/M17/*` counters to an Insights export for resource history. The fixture assets are archived under `%TEMP%/VoxelLand-M17-Baseline/VerificationFixtures` and can be restored under the example project's `Content` folder.
