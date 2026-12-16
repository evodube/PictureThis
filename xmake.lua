-- Picture This: your own pictures on the paintings in your settlements (Fallout 4, F4SE plugin).
-- Built against Dear-Modding CommonLibF4: OG (1.10.163), NG and AE.
includes("lib/commonlibf4")

set_project("PictureThis")
set_version("0.1.29")
set_license("GPL-3.0")
set_languages("c++23")
set_warnings("allextra")
set_encodings("utf-8")
set_allowedarchs("windows|x64")
set_allowedmodes("debug", "releasedbg")
set_defaultarchs("windows|x64")
set_defaultmode("releasedbg")

add_rules("mode.debug", "mode.releasedbg")

-- REL::ID / REL::Offset initializer slots are [OG, NG, AE].
add_defines("COMMONLIB_RUNTIMECOUNT=3")

target("PictureThis", function()
    add_rules("commonlibf4.plugin", {
        name = "PictureThis",
        author = "evodube",
        description = "Your own pictures on the paintings in your settlements.",
        plugin_template = path.join(os.projectdir(), "res/commonlibf4-plugin.cpp.in"),
    })
    set_values("commonlib.plugin.install", false)

    add_files("src/**.cpp")
    add_headerfiles("src/**.h")
    add_includedirs("src", "third_party")

    add_defines("_UNICODE", "UNICODE", "NOMINMAX", "_CRT_SECURE_NO_WARNINGS", "_WIN32_WINNT=0x0A00", "WINVER=0x0A00",
        "_SILENCE_CXX17_CODECVT_HEADER_DEPRECATION_WARNING")
    add_cxxflags("/Zi", "/permissive-", "/Zc:preprocessor", "/EHsc",
        "/wd4100", -- unreferenced parameter
        "/wd4189", -- local variable initialized but not referenced
        "/wd4244", -- conversion, possible loss of data
        "/wd4267", -- size_t conversion
        "/wd5054"  -- enum bitwise ops
    )
    add_syslinks("d3d11", "dxgi", "user32", "kernel32", "ole32", "oleaut32", "shell32", "shlwapi", "windowscodecs", "uuid")

    set_pcxxheader("src/PCH.h")
    set_runtimes("MD")
    set_symbols("debug")
    set_optimize("fastest")
    set_targetdir("build/out/F4SE/Plugins")
end)
