# Mica in WXR

Add this to the WXR root's environment.ini, then close and reopen the app:

    [render]
    Mica=1

Mica is opt-in. WXR_MICA=1 or WXR_MICA=0 overrides the setting for a process.
WXR also accepts a per-user DWORD named Mica under HKCU\Software\WXR\Render
for broker-started applications. To turn Mica off, clear both persistent
settings or use WXR_MICA=0 for testing.

The compatibility layer accepts WinUI 2 BackdropMaterial requests on UWP
CoreWindows and DWM requests for Mica or Mica Alt. It samples the current
desktop wallpaper, not other windows, and updates the material when the
wallpaper changes. It does not force apps without a backdrop request to
be transparent or replace Acrylic.

When Aero is active, WXR keeps the previous usable wallpaper material while
loading a replacement. If there is no cached texture yet, it uses native
Aero glass on DXGI targets rather than painting a solid placeholder.
An inactive Mica window deliberately uses a solid theme color and resumes wallpaper rendering when activated. High-contrast windows continue to use the application fallback.
