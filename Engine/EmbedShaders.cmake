# Bettet Engine/shaders/*.glsl als Zeichenketten ein (cmake -DDIR=... -DOUT=... -P EmbedShaders.cmake).
file(GLOB files "${DIR}/*.glsl")
file(GLOB manifests "${DIR}/manifests/*.json")
list(SORT files)
list(SORT manifests)
list(APPEND files ${manifests})
set(body "// erzeugt aus Engine/shaders/*.glsl - nicht von Hand ändern\n#include \"Shaders.h\"\n#include <cstring>\nnamespace fhvis::shaders {\nnamespace { struct Entry { const char* name; const char* text; };\nconst Entry entries[] = {\n")
foreach(f ${files})
    get_filename_component(name "${f}" NAME_WE)
    if(f MATCHES "\\.json$")
        set(name "manifest_${name}")
    endif()
    file(READ "${f}" text)
    string(LENGTH "${text}" len)
    set(pieces "")
    set(pos 0)
    while(pos LESS len)
        string(SUBSTRING "${text}" ${pos} 6000 chunk)
        string(APPEND pieces "R\"FHVIS(${chunk})FHVIS\"\n")
        math(EXPR pos "${pos} + 6000")
    endwhile()
    string(APPEND body "{ \"${name}\",\n${pieces}},\n")
endforeach()
string(APPEND body "};
}
const char* getEmbedded (const char* name)
{
    for (auto& e : entries) if (std::strcmp (e.name, name) == 0) return e.text;
    return nullptr;
}
}
")
file(WRITE "${OUT}.tmp" "${body}")
execute_process(COMMAND ${CMAKE_COMMAND} -E copy_if_different "${OUT}.tmp" "${OUT}")
