# Mixamo Importer for Unreal Engine

An Unreal Editor plugin for browsing local FBX animations, importing Mixamo characters and motion clips, and batch-retargeting animations to Unreal mannequins.

[![FBX Browser demo showing animation preview in Unreal Editor](docs/media/fbx-browser-demo.jpg)](docs/media/fbx-browser-demo.mp4)

[Watch the FBX Browser demo (MP4)](docs/media/fbx-browser-demo.mp4). The recording shows the original Russian interface. The current build uses English labels.

## Features

| Unreal Editor menu | What you can do |
| --- | --- |
| **Tools → FBX Browser** | Scan a folder and its subfolders, search filenames, filter by automatically generated tags, and preview animation before import. |
| **Tools → Mixamo Importer** | Import a Mixamo character and a batch of animation clips, or import clips onto an existing skeleton. |
| **Tools → Mixamo Retarget** | Check IK chain mappings and batch-retarget imported animations to Manny, Quinn, or the UE4 Mannequin. |

## Install from source

Tested with **Unreal Engine 5.8.3 on Windows x64**. You need a C++ toolchain and Windows SDK compatible with your Unreal Engine installation.

1. Close Unreal Editor.
2. Copy the repository's `MixamoImporter` plugin folder into your project's `Plugins` folder. The descriptor should be at `<Project>/Plugins/MixamoImporter/MixamoImporter.uplugin`.
3. Build your project's editor target in **Development Editor | Win64**. Use the editor target name declared under `Source` in your project, for example `MyProjectEditor`.

   ```powershell
   $ueBuild = 'C:\Program Files\Epic Games\UE_5.8\Engine\Build\BatchFiles\Build.bat'
   $projectFile = 'C:\Projects\MyProject\MyProject.uproject'
   & $ueBuild MyProjectEditor Win64 Development "-Project=$projectFile" -WaitMutex -NoHotReloadFromIDE
   ```

4. Open the project, enable **Mixamo Importer** under **Edit → Plugins** if needed, and restart the editor.

## Browse and import FBX files

1. Open **Tools → FBX Browser** and click **Choose FBX Folder**.
2. Enter part of a filename in **Search FBX filenames**. The browser also extracts up to 16 frequent tags from filenames. Click a tag to apply it alongside your search and click it again to clear it.
3. Select a file and preview its source skeleton with playback, scrubbing, or **Autoplay**. When the mannequin assets are available locally, use **UE4 Mannequin** to switch to the mesh preview.
4. Choose a **Content Browser Folder** or type a project path. The default is `/Game/AnimConverted`. For an animation-only FBX, select a **Compatible Skeleton**.
5. Click **Import Selected FBX** to import the whole file. For a file with multiple clips, the plugin creates a subfolder named after the FBX.

### Optional mannequin preview

FBX Browser first checks for a locally installed mannequin at `Plugins/MixamoImporter/Content/UE4_Mannequin/Mesh/SK_Mannequin.uasset`. That installation includes the mesh, skeleton, materials, and textures.

On a fresh clone, add Epic's [Animation Starter Pack](https://www.fab.com/listings/98ff449d-79db-4f54-9303-75486c4fb9d9) to the Unreal project through Fab. FBX Browser uses the mannequin at `/Game/AnimStarterPack/UE4_Mannequin/Mesh/SK_Mannequin` when the local plugin installation has no mannequin. Source-skeleton preview works without either installation.

## Import and retarget in batches

- In **Tools → Mixamo Importer**, add a Mixamo character downloaded **With Skin**, or select an existing skeleton. Add the animation FBXs downloaded **Without Skin**, choose a destination under `/Game`, and click **Import**. The importer skips existing assets, so you can resume a canceled batch with the same destination and skeleton.
- To retarget, select imported Animation Sequences in the Content Browser and open **Tools → Mixamo Retarget**. Choose the source and target Skeletal Meshes, optionally supply an IK Retargeter, and click **Check Chains**. Choose the output folder and click **Retarget Animations**.

## Update the plugin

Close the editor before replacing plugin sources, then build your project's editor target again. Keep each project's generated `Binaries` and `Intermediate` local to that project.

If Live Coding reports `LNK2011` and the patch path points to another project or a temporary build host, close the editor and clear the generated `Binaries` and `Intermediate` folders inside the installed plugin. Rebuild the editor target and reopen the project before retrying Live Coding.

## Development

Run `Automation RunTests MixamoImporter` in the Unreal Editor Output Log. See [development notes](docs/development-notes.md) for the test matrix, test asset configuration, and known validation limits.
