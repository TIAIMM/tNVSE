// From the repository root in a Win32 MSVC developer prompt:
// cl /nologo /std:c++20 /EHsc /utf-8 /DNOMINMAX /Icommonlib_nv/Include/Utils /Itnvse/Src /Itnvse/Src/font tests/korean_inventory_encoding.cpp tnvse/Src/font/encoding.cpp
// korean_inventory_encoding.exe
#include "encoding.h"

#include <iostream>
#include <string>

UINT32 g_uiEncoding = 4;
UINT32 g_usingWinEncoding = 949;
bool g_bEnableUTF8 = true;
bool g_bEnableMultibyteFontHook = true;

namespace
{
    int failures = 0;

    void Check(bool condition, const char* label)
    {
        if (!condition)
        {
            std::cerr << "FAIL: " << label << '\n';
            ++failures;
        }
    }

    std::string Compose(const char* first, const char* second)
    {
        std::string encodedFirst;
        std::string encodedSecond;
        return std::string(fonthook::NormalizeUiTextFragment(first, encodedFirst))
            + fonthook::NormalizeUiTextFragment(second, encodedSecond);
    }

}

int main()
{
    const std::string itemUtf8 = "11 .357 매그넘 탄약 [50]";
    const std::string itemCp949 = "11 .357 \xB8\xC5\xB1\xD7\xB3\xD1 \xC5\xBA\xBE\xE0 [50]";
    const std::string added = " \xC3\xDF\xB0\xA1\xB5\xCA";
    const std::string removed = " \xC1\xA6\xB0\xC5\xB5\xCA";
    const std::string equipped = "\xC0\xE5\xC2\xF8\xB5\xC7\xBE\xFA\xBD\xC0\xB4\xCF\xB4\xD9. : ";
    const std::string unequipped = "\xC0\xE5\xC2\xF8\xC7\xD8\xC1\xA6 \xB5\xC7\xBE\xFA\xBD\xC0\xB4\xCF\xB4\xD9. : ";

    Check(!fonthook::IsValidUTF8With3ByteMin((unequipped + itemUtf8).c_str()),
        "mixed notification is rejected by whole-string UTF-8 detection");
    Check(Compose(itemUtf8.c_str(), added.c_str()) == itemCp949 + added, "added");
    Check(Compose(itemUtf8.c_str(), removed.c_str()) == itemCp949 + removed, "removed");
    Check(Compose(equipped.c_str(), itemUtf8.c_str()) == equipped + itemCp949, "equipped");
    Check(Compose(unequipped.c_str(), itemUtf8.c_str()) == unequipped + itemCp949, "unequipped");
    Check(Compose(itemUtf8.c_str(), " 추가됨") == itemCp949 + added, "both fragments UTF-8");
    Check(Compose(itemUtf8.c_str(), " \xC1\xA6\xB0\xC5") == itemCp949 + " \xC1\xA6\xB0\xC5",
        "custom inventory wording");
    Check(Compose(itemCp949.c_str(), added.c_str()) == itemCp949 + added, "all CP949 suffix");
    Check(Compose(unequipped.c_str(), itemCp949.c_str()) == unequipped + itemCp949, "all CP949 prefix");
    Check(Compose("11 .357", removed.c_str()) == "11 .357" + removed, "ASCII item");

    const std::string dualValidName = "\xEC\xB4\x9D\xEC\x95\x8C";
    Check(MultiByteToWideChar(949, MB_ERR_INVALID_CHARS,
        dualValidName.c_str(), -1, nullptr, 0) != 0
        && fonthook::IsValidUTF8With3ByteMin(dualValidName.c_str()), "dual-valid fixture");
    Check(Compose(dualValidName.c_str(), added.c_str()) == dualValidName + added,
        "dual-valid CP949 name keeps its original bytes");

    std::string recovered;
    Check(fonthook::NormalizeInventoryMessage((itemUtf8 + added).c_str(), added.c_str() + 1, recovered)
        && recovered == itemCp949 + added, "plugin pickup after the live label is known");
    Check(fonthook::NormalizeInventoryMessage((unequipped + itemUtf8).c_str(), unequipped.c_str(), recovered)
        && recovered == unequipped + itemCp949, "plugin unequip with a separator inside the setting");
    Check(!fonthook::NormalizeInventoryMessage((dualValidName + added).c_str(), added.c_str() + 1, recovered),
        "HUD fallback preserves a valid CP949 notification");
    Check(!fonthook::NormalizeInventoryMessage((itemUtf8 + added).c_str(), "different setting", recovered),
        "HUD fallback observes the live label");

    const auto invalidName = itemUtf8 + "\xED\xA0\x80";
    Check(Compose(unequipped.c_str(), invalidName.c_str()) == unequipped + invalidName,
        "invalid Unicode is not reinterpreted");

    g_bEnableUTF8 = false;
    Check(Compose(unequipped.c_str(), itemUtf8.c_str()) == unequipped + itemUtf8, "UTF-8 disabled");
    g_bEnableUTF8 = true;
    g_bEnableMultibyteFontHook = false;
    Check(Compose(unequipped.c_str(), itemUtf8.c_str()) == unequipped + itemUtf8, "multibyte hooks disabled");

    if (failures == 0)
        std::cout << "19 Korean inventory encoding checks passed.\n";
    return failures != 0;
}
