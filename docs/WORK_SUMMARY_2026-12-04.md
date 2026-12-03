# Windows 7 UI compatibility work summary

Date: December 4, 2026.

Base revision: `af11a8cc7f65b522ea25a6bb72351b247e314d7b`.

This change set improves window hosting, DPI handling, rendering and resource loading for UWP applications running through WXR on Windows 7 SP1 x64. Runtime checks focus on Windows Clock and a UWP template application. Changes to shared runtime APIs also provide infrastructure used by Windows App SDK applications; they do not establish compatibility with every WinUI 3 application.

## Implemented behavior

### Window hosting and application title bars

- Host an extended CoreWindow inside a native `WXR.ApplicationFrame` window.
- Track `ExtendViewIntoTitleBar` and expose the application's own title and navigation controls.
- Keep native Windows caption buttons visible by excluding their bounds from the content window's region.
- Update content bounds and caption clipping after resize, maximize, restore and theme changes.
- Preserve native hit testing for caption controls, window dragging, edges and corners.
- Forward client input to XAML while leaving non-client mouse interaction to Windows.
- Use actual window visibility when the Windows 10 title-bar visibility cache has not been populated.

Main files: `src/layer/wxrshell.inc`, `src/layer/wxrinput.inc`, `src/layer/wxrldr.inc`.

### DPI, layout and text

- Report consistent system DPI and scale factors across window, device and private scaling APIs.
- Initialize process DPI awareness before creating application windows.
- Implement physical-to-relative and relative-to-physical rectangle conversion.
- Report client bounds in the coordinate space expected by XAML.
- Notify current-window and monitor listeners after the window is ready to receive callbacks.
- Use session DPI for composition drawing surfaces and keep glyph masks at their final pixel size.

Main files: `src/layer/wxrapisets.inc`, `src/layer/wxrwin8.inc`, `src/layer/wxruser.inc`, `src/layer/wxrpump.inc`, `src/dcomp/src/comp_surface.c`, `src/dcomp/src/dcomp_textproxy.c`.

### Wallpaper tint and splash screen

- Share wallpaper sampling between the renderer and splash screen through `src/common/wxr_mica.h`.
- Decode the desktop wallpaper with WIC and sample it at 16 by 16 pixels.
- Blend 20 percent wallpaper color with 80 percent theme background color.
- Cache wallpaper sampling and refresh it after settings or theme notifications.
- Fill hosted CoreWindow backgrounds with the theme tint when the XAML root is transparent.
- Display the manifest splash logo on the same wallpaper-tint implementation, retaining image scaling and first-frame handoff.

The splash uses a light `0xF9F9F9` base. The renderer uses the last recognized opaque theme background, with the same light base as its default.

Main files: `src/common/wxr_mica.h`, `src/dcomp/src/dcomp_render.c`, `src/layer/wxrldr.inc`, `build.ps1`.

### Composition rendering and animated geometry

- Present composition targets through a D3D11 texture, staging readback and a GDI-backed window surface.
- Correct gradient mapping and apply gradient transforms.
- Implement path trimming, including ranges crossing the end of a path.
- Interpolate compatible path geometries for path key-frame animations.
- Retain and release path key-frame resources throughout animation replacement and completion.
- Provide optional rendering snapshots and timing diagnostics.

The presentation path performs GPU-to-CPU readback and a CPU copy each frame. These changes are compatibility work, not evidence of a fully GPU-only presentation path or a measured performance improvement.

Main files: `src/dcomp/src/dcomp_render.c`, `src/dcomp/src/comp_visual.c`, `src/dcomp/src/comp_shapes.c`, `src/dcomp/src/comp_anim.c`, `src/dcomp/src/comp_expr.c`, `src/dcomp/src/comp_types.h`, `src/dcomp/src/path_ops.h`.

### Resources, activation and system integration

- Expose manifest resource properties through package and application resource contexts.
- Handle resource references through the MRM resource-manager API set.
- Bridge private URI combination to Windows 7 URI services.
- Supply a runtime API-contract fallback for dynamic loading.
- Add MTA usage entry points required by runtime consumers.
- Size the launcher import block to the actual DLL name and available writable image space.
- Map accent colors to Windows personalization and synchronize animation preference with `SPI_GETCLIENTAREAANIMATION`.
- Expand exception diagnostics with optional register-based memory inspection through `WXR_EXC_PEEK`.

Main files: `src/layer/wxrpackage.inc`, `src/layer/wxractivation.inc`, `src/layer/wxruri.inc`, `src/layer/wxrbuiltin.inc`, `src/layer/wxrwin8.inc`, `src/layer/wxrsys.def`, `src/launcher/wxrlaunch.inc`, `src/launcher/wxrrun.c`.

## Build

Use the dependencies described in the repository README. From the repository root:

```powershell
.\build.ps1 layer,dcomp,launcher
```

The shared wallpaper helper requires the layer target to link `uuid`; `build.ps1` includes that dependency.

`src/dcomp/gen/comp_stubs.c` is part of this change set. Include it along with the handwritten composition implementations and the new headers.

## Validation

The layer, composition DLL and launcher targets compile successfully with the existing MinGW-w64 toolchain. `git diff --check` passes.

The following window interactions were exercised in the Windows 7 VM during this work:

- Native minimize and maximize button clicks.
- Minimize/restore and maximize/restore cycles on the same application process.
- Caption dragging and right-edge mouse resizing.
- Visibility of all three native caption buttons after restore.
- UWP template navigation-pane interaction.

The final wallpaper-tint implementation was checked in the VM at startup and after the template's main interface appeared. The splash displays its logo against an opaque wallpaper-tinted background, and the main interface retains readable text and its native caption controls.

`tools/native/pathcheck.c` checks two path-trimming cases and a path-interpolation midpoint. It passes on the development host:

```text
arc 31.41 expected 31.42
arc 12.56 expected 12.57
midpoint bounds 10 20 20 30
```

To build and run that check:

```powershell
& .\deps\toolchain\x\mingw64\bin\gcc.exe -O2 -DCOBJMACROS `
    -o .\out\tools\pathcheck.exe .\tools\native\pathcheck.c -ld2d1 -luuid -lm
& .\out\tools\pathcheck.exe
```

Create `out/tools` first if it does not already exist.

## Review notes

- The private API and binary-hook paths target the Windows 10 runtime layout used by this checkout. Review byte signatures and offsets before using other runtime builds.
- The WARP escape guard in `src/layer/wxrdx.inc` checks a specific Windows 7 D3D11 function offset and signature.
- Window lifecycle, high-contrast behavior, dark themes, multiple monitors and long-running sessions need broader regression coverage.
- The Clock screenshot in the README is a visual example; its network warning does not establish network or account compatibility.
- Local VM credentials, deployment scripts, diagnostic captures, downloaded applications and build outputs are outside the upstream source change set.
