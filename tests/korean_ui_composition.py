"""Compile the UI composition routines with stubbed game inputs.

Run python tests/korean_ui_composition.py in a Win32 MSVC developer prompt.
"""
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
SOURCE = ROOT / "tnvse/Src"


def functions(file, signatures):
    source = (SOURCE / file).read_text(encoding="utf-8-sig")
    result = []
    for signature in signatures:
        start = source.index(signature)
        opening = source.index("{", start)
        depth = 0
        for end in range(opening, len(source)):
            if source[end] == "{":
                depth += 1
            elif source[end] == "}":
                depth -= 1
                if depth == 0:
                    result.append(source[start:end + 1])
                    break
        else:
            raise ValueError(signature)
    return "\n".join(result)


stubs = r'''
#include "encoding.h"

#include <cstring>
#include <iostream>

UINT32 g_uiEncoding = 4;
UINT32 g_usingWinEncoding = 949;
bool g_bEnableUTF8 = true;
bool g_bEnableMultibyteFontHook = true;
std::string g_sOptionalStructuralParticle;
using namespace fonthook;

const std::string korean = "한글";
const std::string korean949 = "\xC7\xD1\xB1\xDB";
const std::string door949 = "\xB9\xAE";
const std::string level949 = "\xB7\xB9\xBA\xA7 ";
const std::string lockMessage = "This lock cannot be picked. It requires a key to open.";
bool haveTranslation = true;
bool TranslateText(const char* source, std::string& out)
{
    if (std::strcmp(source, "cell")) return false;
    out = korean;
    return true;
}

bool TryTranslateExactText(const std::string& source, std::string& out, int)
{
    if (!haveTranslation || source != lockMessage) return false;
    out = korean;
    return true;
}

struct IconFont
{
    std::string path;
    void AddTextIcon(const char* input) { path = input; }
};

struct FontManager
{
    IconFont* pFont[1] = {};
    static FontManager* GetSingleton() { return nullptr; }
};

namespace text_safety
{
    constexpr size_t kRetailReplacementNameMaxBytes = 0x7f;
    constexpr size_t kRetailReplacementOutputCapacity = 0x400;
}

bool hasGlyphs = true;
bool HasRichTextExtraGlyphs() { return hasGlyphs; }
UInt32 GetRichTextCharType(UInt8) { return 0; }
std::string replacementValue;
void Interface_FindTextReplacementString(const char*, char* buffer, size_t size, bool)
{
    strcpy_s(buffer, size, replacementValue.c_str());
}
'''

checks = r'''
int main()
{
    int failures = 0;
    int count = 0;
    const auto check = [&](bool result, const char* label)
    {
        ++count;
        if (!result) { ++failures; std::cerr << "FAIL: " << label << '\n'; }
    };
    check(BuildDoorPromptKOR(door949.c_str(), " ", korean.c_str(), false)
        == korean949 + " " + door949, "Korean door prompt");
    check(BuildDoorPromptCHS(door949.c_str(), " ", "cell", true)
        == " " + korean949 + door949, "translated destination in reordered prompt");
    check(BuildDoorPromptKOR(door949.c_str(), " ", korean949.c_str(), false)
        == korean949 + " " + door949, "already CP949 door prompt");
    g_bEnableUTF8 = false;
    check(BuildDoorPromptKOR(door949.c_str(), " ", korean.c_str(), false)
        == korean + " " + door949, "UTF-8 option disabled");
    g_bEnableUTF8 = true;

    std::string output;
    check(TryTranslateEngineLockPrefix((lockMessage + " " + korean).c_str(), output)
        && output == korean949 + " " + korean949, "UTF-8 key name after lock text");
    check(TryTranslateEngineLockPrefix((lockMessage + "\n" + korean949).c_str(), output)
        && output == korean949 + "\n" + korean949, "CP949 key name after lock text");
    check(!TryTranslateEngineLockPrefix((lockMessage + "suffix").c_str(), output),
        "lock prefix must end at a boundary");
    haveTranslation = false;
    check(!TryTranslateEngineLockPrefix(lockMessage.c_str(), output), "lock dictionary entry required");

    const auto normalize = [](const char* input) -> std::string
    {
        std::string storage;
        return NormalizeUiTextFragment(input, storage);
    };
    const std::string title = "볼트 거주자";
    const std::string title949 = "\xBA\xBC\xC6\xAE \xB0\xC5\xC1\xD6\xC0\xDA";
    check(normalize(level949.c_str()) + "1: " + normalize(title.c_str())
        == level949 + "1: " + title949, "save preview normalizes the title before joining it");
    check(normalize("레벨 ") + "5: " + normalize("\xBD\xC3\xB9\xCE")
        == level949 + "5: \xBD\xC3\xB9\xCE", "save preview with UTF-8 label and CP949 title");
    check(normalize("[화술") + " 25/50]  " + normalize("말해 주세요")
        == UTF8ToMultiByteStr("[화술 25/50]  말해 주세요", 949), "skill check text");
    check(normalize("힘") + " 6 " + normalize("또는") + " " + normalize("\xC1\xF6\xB4\xC9")
        == UTF8ToMultiByteStr("힘 6 또는 지능", 949), "perk alternative requirement");
    check(normalize("\xBD\xBA\xC6\xBD\xC6\xD1") + " " + normalize("효과가 사라졌습니다.")
        == normalize("\xBD\xBA\xC6\xBD\xC6\xD1") + UTF8ToMultiByteStr(" 효과가 사라졌습니다.", 949),
        "healing effect expiry text");
    check(normalize("당신의") + " " + normalize("\xC1\xF6\xB4\xC9") + " " + normalize("감소했습니다.")
        == UTF8ToMultiByteStr("당신의 지능 감소했습니다.", 949), "attribute reduction notification");

    const std::string skill949 = "\xC0\xC7\xC7\xD0";
    const std::string bookPrefix = "영구 효과:";
    check(NormalizeSkillEffectLine(bookPrefix + " " + skill949 + " +2.25", skill949.c_str(), output)
        && output == UTF8ToMultiByteStr(bookPrefix, 949) + " " + skill949 + " +2.25",
        "Stewie book-effect prefix with fractional bonus");
    check(!NormalizeSkillEffectLine(bookPrefix + " " + skill949 + " +2% for 10s", skill949.c_str(), output),
        "regular timed effect is not a book-effect line");
    UInt32 code = 0;
    check(TryDecodeDoubleByte("\x91\x41", code) && code == 0x9141u
        && !TryDecodeDoubleByte("\x92 ", code), "DBCS pair and standalone quote are distinguishable");

    IconFont font;
    FontManager manager{{&font}};
    UInt32 index = 0;
    output = door949;
    replacementValue = korean;
    check(TryAppendRichTextReplacement(&manager, "&text;", index, output)
        && index == 6 && output == door949 + korean949, "UTF-8 replacement in CP949 rich text");
    index = 0;
    output.clear();
    hasGlyphs = false;
    check(TryAppendRichTextReplacement(&manager, "&text;", index, output)
        && output == korean, "rich text without extra glyphs");
    index = 0;
    output.clear();
    replacementValue = "\\icon.dds";
    check(TryAppendRichTextReplacement(&manager, "&text;", index, output)
        && output == "\x01" && font.path == "icon.dds", "replacement icon remains intact");

    std::cout << count << " Korean UI composition checks, " << failures << " failures.\n";
    return failures != 0;
}
'''

test_source = stubs + "\n" + "\n".join([
    functions("font/text_hooks.cpp", [
        "std::string GetDoorStructuralParticle(", "const char* SafeCString(",
        "const char* TranslateDoorPiece(",
        "const char* TranslateDoorToPiece(", "std::string BuildDoorPromptCHS(",
        "std::string BuildDoorPromptKOR(",
    ]),
    functions("dictionary/dictionary_translate.cpp", ["static bool TryTranslateEngineLockPrefix("]),
    functions("font/font_manager.cpp", ["bool TryAppendRichTextReplacement("]),
]) + checks

with tempfile.TemporaryDirectory() as directory:
    work = Path(directory)
    (work / "composition.cpp").write_text(test_source, encoding="utf-8")
    subprocess.run([
        "cl", "/nologo", "/std:c++20", "/EHsc", "/utf-8", "/DNOMINMAX",
        f"/I{ROOT / 'commonlib_nv/Include/Utils'}", f"/I{SOURCE}", f"/I{SOURCE / 'font'}",
        f"/I{SOURCE / 'game'}", "composition.cpp", str(SOURCE / "font/encoding.cpp"),
        "/Fe:composition.exe",
    ], cwd=work, check=True)
    subprocess.run([str(work / "composition.exe")], cwd=work, check=True)