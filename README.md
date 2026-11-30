<div align="center">

  <!-- Header image placeholder. Replace the plugin icon with a terrain screenshot when ready. -->
  <img src="Resources/Icon128.png" alt="VoxelLand plugin icon" width="128">

  <h1>VoxelLand</h1>

  <p>Graph-driven voxel terrain for Unreal Engine</p>

  <p>
    <img src="https://img.shields.io/badge/Unreal%20Engine-5.7-313131?style=flat-square" alt="Unreal Engine 5.7">
    <img src="https://img.shields.io/badge/C%2B%2B-Unreal%20Plugin-00599C?style=flat-square" alt="C++ Unreal plugin">
    <img src="https://img.shields.io/badge/Status-Work%20in%20Progress-E3A008?style=flat-square" alt="Work in progress">
    <a href="LICENSE"><img src="https://img.shields.io/badge/License-MIT-2E8555?style=flat-square" alt="MIT license"></a>
  </p>

  <p>
    <img src="https://img.shields.io/badge/Terrain-Height%20%26%20Direct%20Density-356B50?style=flat-square" alt="Height and Direct Density terrain">
    <img src="https://img.shields.io/badge/Worlds-Finite%20%26%20Infinite-356B50?style=flat-square" alt="Finite and Infinite worlds">
    <img src="https://img.shields.io/badge/Editor-Graph%20Preview-6254A3?style=flat-square" alt="Editor graph previews">
    <img src="https://img.shields.io/badge/Placement-Unreal%20PCG-6254A3?style=flat-square" alt="Unreal PCG placement">
    <img src="https://img.shields.io/badge/Testing-Manual%20%26%20Automated-0E7490?style=flat-square" alt="Manual and automated testing">
    <img src="https://img.shields.io/badge/Caves-Currently%20Broken-B91C1C?style=flat-square" alt="Caves are currently broken">
  </p>

</div>

VoxelLand generates terrain at runtime from graphs you author in Unreal Editor. Use it for a bounded map with an authored edge or an expanding world that streams terrain in chunks around the player. The plugin also provides tools for previewing terrain, assigning surface materials, scattering foliage and props, and querying the terrain for collision and navigation.

> [!IMPORTANT]
> VoxelLand is a **work in progress**. It has been tested manually in Unreal and with automated tests, but bugs can still appear with particular seeds, graphs, settings, hardware, or gameplay situations. **Procedural caves currently do not work, and cave automation has failing tests.** Leave cave generation disabled.

## Start with an example

In the Unreal Content Browser, show plugin content and open **VoxelLand → Examples**. Start with **WC_RollingHills** and **TG_RollingHills** to see how a world config and terrain graph fit together. Duplicate the assets before experimenting if you want to keep the originals as a reference.

<img width="1280" height="720" alt="graph_example" src="https://github.com/user-attachments/assets/f1ecd724-9e63-4155-9496-a2ef822a3862" />


| Example | What to look at |
| --- | --- |
| **Rolling Hills** and **Mountain Biome** | Compare two Height Terrain recipes. Open their world configs alongside their terrain graphs to see where the seed, terrain output, and scale are set. |
| **DA_DirectDensityWorld** | Inspect a world config that uses a three-dimensional density field to describe solid and empty space. |
| **TerrainMaterials** | Open **WC_GrassPatches** and **MG_GrassPatches** to see how an editable material graph blends surfaces from a palette. |
| **PCGForest** | Open **ForestPreview**, select **Forest · Editor Preview**, and click **Generate Preview**. **ForestInfinite** shows terrain and placement streaming during Play. |
| **OutdoorLighting** | Press Play from **Flight Start** to see distant terrain, terrain materials, and lighting together. |
| **SdfWalking** and **ChaosPlayground** | Try character movement over generated terrain in **SdfWalking**. In **ChaosPlayground**, watch physics props land on the terrain. |

## Default workflow

1. **Create a Terrain Graph.** In the Content Browser, choose **Create → VoxelLand → Terrain Graph**. Connect nodes such as noise, remapping, and math to a named **Float Output**. Start with one output and use a **Graph Function** asset when you want to reuse a group of nodes across graphs.
2. **Create a World Config.** Assign your **Terrain Graph** and choose the named **Terrain Output** under **World**. A new config starts as **Finite** with **Height Terrain**. Height Terrain interprets the graph as elevation and is a starting point for hills and mountains. **Direct Density** interprets the graph as a 3D field. Set the seed and voxel size, then adjust the terrain scale or elevation for your chosen source. Use **Infinite** when you want a world that expands as the player moves. World-wide erosion is available for finite Height Terrain.
3. **Preview the terrain.** Save the graph and config. In the graph editor, select the World Config and preview **Terrain** or inspect a named output. For an in-level preview of a finite world, place **VoxelLand Terrain Preview**, assign the World Config, and click **Generate Preview**.
4. **Add terrain surfaces when you need them.** Create a **Surface Material** for each surface, such as grass, soil, or rock. Collect the surfaces in a **Material Palette**, bake the palette, and assign it to a **Material Setup**. Reference the setup from the World Config. Use the setup's elevation and slope rules for simple blends, or add a **Material Graph** under **Appearance** for graph-controlled blends.
5. **Add foliage or props when you need them.** A VoxelLand **Mask Graph** supplies named weights, such as **Forest Density**, that tell Unreal's **PCG Graph** where to place things. Assign the Mask Graph under **PCG** in World Config, then configure the placement layer with a PCG Graph and meshes. The forest examples show how these assets work together.
6. **Play the world.** For a simple example, give a **VoxelLand PCG World** actor the World Config and press Play. If your game owns the startup flow, call **Initialize from Config** on its VoxelLand World actor from Blueprint or C++. The editor preview actor is only used in the editor.

## Feature checklist

<img width="1280" height="720" alt="ViewPreview" src="https://github.com/user-attachments/assets/b651cbeb-f0f5-461e-ae50-928d9e89b38c" />


Checked items are implemented for supported configurations. Several have opt-in settings or require integration by the host game.

### Implemented

- [x] Custom Terrain Graphs, reusable Graph Functions, named outputs, and editor previews.
- [x] Height Terrain and Direct Density generation in finite and infinite worlds.
- [x] Global erosion for finite Height Terrain, with height detail and overhang controls on supported height configurations.
- [x] Chunk streaming, distance-based levels of detail (LOD), and an optional distant terrain layer for supported worlds.
- [x] Surface Material assets, baked Material Palettes, Material Setups, rule-based surface blending, and Material Graphs.
- [x] Terrain-aware foliage and prop placement with Unreal PCG and named Mask Graph outputs.
- [x] Density-based collision queries and a character walking example, plus opt-in Chaos terrain collision for physics props.
- [x] Surface geometry export for navigation and an optional [Recast/Detour companion](Extras/VoxelLandRecast/) for tile-based pathfinding.
- [x] Iris-based multiplayer terrain startup and spawn-readiness checks for host projects that configure them.
- [x] Shipped example assets and maps, plus Unreal automation tests for generation, streaming, rendering, and editor workflows.

### Open

- [ ] Make procedural caves work and fix the failing cave automation tests.
- [ ] Complete validation of generation-time shaping tools such as stamps and local filters across supported world configurations.
- [ ] Expand testing across seeds, graph combinations, streaming boundaries, packaged builds, and multiplayer setups.
- [ ] Verify behavior and performance on more platforms and hardware configurations.

## Documentation

Detailed authoring guides, C++ integration notes, and troubleshooting will live in the GitHub Wiki.

## License

VoxelLand is licensed under the MIT License. See [LICENSE](LICENSE) for the full text.
