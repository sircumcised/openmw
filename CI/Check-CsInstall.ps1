# Fails when the install folder of an editor-only build lacks a file that OpenMW-CS needs.
# The DLLs are the imports of openmw-cs.exe and of its plugins, followed recursively. System DLLs are left out.
param(
    [Parameter(Mandatory)][string] $InstallDir,
    [string] $SourceDir = (Join-Path $PSScriptRoot "..")
)

$needed = @(
    "openmw-cs.exe"
    "openmw.cfg"
    "defaults-cs.bin" # empty as long as files/openmw-cs.cfg is
    "defaults.bin" # settings of the game, read by the Game view

    "OpenThreads.dll", "osg.dll", "osgAnimation.dll", "osgDB.dll", "osgFX.dll", "osgGA.dll", "osgManipulator.dll"
    "osgParticle.dll", "osgShadow.dll", "osgSim.dll", "osgTerrain.dll", "osgText.dll", "osgUI.dll", "osgUtil.dll"
    "osgViewer.dll", "osgVolume.dll"
    "Qt6Core.dll", "Qt6Gui.dll", "Qt6Network.dll", "Qt6OpenGL.dll", "Qt6OpenGLWidgets.dll", "Qt6Svg.dll"
    "Qt6Widgets.dll"
    "SDL2.dll", "lz4.dll", "zlib1.dll", "boost_program_options-*.dll", "boost_filesystem-*.dll"
    "brotlicommon.dll", "brotlidec.dll", "bz2.dll", "collada-dom*.dll", "freetype.dll", "iconv-2.dll", "jpeg62.dll"
    "libpng16.dll", "libxml2.dll", "minizip.dll", "uriparser.dll"

    "platforms/qwindows.dll"
    "styles/qwindowsvistastyle.dll"
    "imageformats/qsvg.dll"
    "iconengines/qsvgicon.dll"
)

$needed += "bmp", "dae", "dds", "freetype", "jpeg", "ktx", "osg", "png", "tga", "serializers_osg" |
    ForEach-Object { "osgPlugins-*/osgdb_$_.dll" }

$needed += "resources/version", "resources/defaultfilters", "resources/vfs/builtin.omwscripts"
$needed += "resources/vfs-mw/builtin.omwscripts"

$shaders = (Resolve-Path (Join-Path $SourceDir "files/shaders")).Path
$needed += Get-ChildItem $shaders -Recurse -File | Where-Object Name -ne "CMakeLists.txt" |
    ForEach-Object { "resources/shaders/" + [IO.Path]::GetRelativePath($shaders, $_.FullName).Replace("\", "/") }

$missing = @($needed | Where-Object { -not (Test-Path (Join-Path $InstallDir $_) -PathType Leaf) })
if ($missing) {
    "::error::The editor package lacks $($missing.Count) of $($needed.Count) files: $($missing -join ', ')"
    exit 1
}
"All $($needed.Count) files of the editor package are there."
