#include "ui_text_composition.h"

#include "ActorValue.hpp"
#include "BSString.hpp"
#include "Tile.hpp"
#include "game_hooks.h"
#include "encoding.h"
#include "hook_site.h"
#include "load_config.h"

#include <bit>

namespace fonthook
{
	namespace
	{
		constexpr SIZE_T kRetailStringFormat = 0x406F60;
		constexpr SIZE_T kRetailBufferFormat = 0x406D00;
		constexpr SIZE_T kRetailBufferAppend = 0x406D50;

		template<typename T>
		struct FormatArgument
		{
			T value;
			T Get() const { return value; }
		};

		template<>
		struct FormatArgument<const char*>
		{
			explicit FormatArgument(const char* source)
				: value(NormalizeUiTextFragment(source, encoded)) {}

			const char* Get() const { return value; }

			std::string encoded;
			const char* value;
		};

		template<typename... Args>
		int __cdecl FormatGameString(BSStringT<char>* string, const char* format, Args... args)
		{
			return CdeclCall<int>(kRetailStringFormat, string,
				FormatArgument<const char*>{format}.Get(), FormatArgument<Args>{args}.Get()...);
		}

		template<typename... Args>
		int __cdecl FormatGameBuffer(char* buffer, int capacity, const char* format, Args... args)
		{
			return CdeclCall<int>(kRetailBufferFormat, buffer, capacity,
				FormatArgument<const char*>{format}.Get(), FormatArgument<Args>{args}.Get()...);
		}

		int __cdecl AppendGameBuffer(char* buffer, int capacity, const char* text)
		{
			return CdeclCall<int>(kRetailBufferAppend, buffer, capacity,
				FormatArgument<const char*>{text}.Get());
		}

		int __cdecl FormatAttributeReduction(char* buffer, const char* format,
			const char* pronoun, const char* name, const char* verb)
		{
			// Retail's local array ends with a separate flag.
			return FormatGameBuffer(buffer, 207, format, pronoun, name, verb);
		}

				int __cdecl AppendPrerequisite(char* buffer, int capacity, const char* text)
		{
			// The Stewie perk-menu fix can append the live sOr word inside its
			// own formatting call. Split that word at the subsequent append.
			const auto connector = ThisStdCall<const char*>(0x403DF0,
				reinterpret_cast<void*>(0x11D324C));
			if (!text || !connector || !*connector)
				return AppendGameBuffer(buffer, capacity, text);

			const std::string_view source(text);
			const auto separator = std::string(" ") + connector + " ";
			const auto position = source.find(separator);
			if (position == source.npos)
				return AppendGameBuffer(buffer, capacity, text);

			const std::string prefix(source.substr(0, position));
			const std::string suffix(source.substr(position + separator.size()));
			std::string composed = FormatArgument<const char*>{prefix.c_str()}.Get();
			composed += ' ';
			composed += FormatArgument<const char*>{connector}.Get();
			composed += ' ';
			composed += FormatArgument<const char*>{suffix.c_str()}.Get();
			return CdeclCall<int>(kRetailBufferAppend, buffer, capacity, composed.c_str());
		}

		constexpr SIZE_T kBookReadFormatCall = 0x5151C2;
		SIZE_T s_bookReadFormatter = kRetailStringFormat;

		int __cdecl FormatBookRead(BSStringT<char>* string, const char* format,
			const char* skill, UInt32 amountBits)
		{
			if (s_bookReadFormatter == kRetailStringFormat)
				return FormatGameString(string, format, skill, std::bit_cast<int>(amountBits));

			// Stewie's formatter receives the fractional bonus in the same stack
			// slot and implements the tweak's rounding and display conventions.
			CdeclCall<void>(s_bookReadFormatter, string,
				FormatArgument<const char*>{format}.Get(),
				FormatArgument<const char*>{skill}.Get(), std::bit_cast<float>(amountBits));
			return 0;
		}

		bool IsStewieCode(SIZE_T address)
		{
			const HMODULE stewie = GetModuleHandleW(L"nvse_stewie_tweaks.dll");
			HMODULE owner = nullptr;
			return stewie && GetModuleHandleExW(
				GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<LPCWSTR>(address), &owner) && owner == stewie;
		}

		void InstallBookReadFormatter()
		{
			const hook_site::RelCallSite site{
				"Book skill notification", kBookReadFormatCall, kRetailStringFormat, &FormatBookRead,
			};
			SIZE_T target = 0;
			if (!site.ReadTarget(target) || target == site.replacementTarget)
				return;
			// Stewie changes the value pushed at 0x51519D from int to float.
			constexpr UInt8 stewieFloatArgument[]{0x8B, 0x45, 0xDC, 0x0F, 0x1F, 0x44, 0, 0};
			if (target != kRetailStringFormat
				&& !(IsStewieCode(target) && std::memcmp(reinterpret_cast<const void*>(0x51519D),
					stewieFloatArgument, sizeof(stewieFloatArgument)) == 0))
				return;
			s_bookReadFormatter = target;
			WriteRelCall(site.callAddress, site.replacementTarget);
		}

		constexpr SIZE_T kPerkDescriptionAppendCall = 0x5EC026;
		SIZE_T s_perkDescriptionAppend = kRetailBufferAppend;

		int __cdecl AppendPerkDescription(char* buffer, int capacity, const char* text)
		{
			if (s_perkDescriptionAppend == kRetailBufferAppend)
				return AppendGameBuffer(buffer, capacity, text);

			// Retain Stewie's bounded append for unusually long descriptions.
			CdeclCall<void>(s_perkDescriptionAppend, buffer, capacity,
				FormatArgument<const char*>{text}.Get());
			return 0;
		}

		void InstallPerkDescriptionAppend()
		{
			const hook_site::RelCallSite site{
				"Perk description", kPerkDescriptionAppendCall, kRetailBufferAppend, &AppendPerkDescription,
			};
			SIZE_T target = 0;
			if (!site.ReadTarget(target) || target == site.replacementTarget
				|| (target != kRetailBufferAppend && !IsStewieCode(target)))
				return;
			s_perkDescriptionAppend = target;
			WriteRelCall(site.callAddress, site.replacementTarget);
		}

		// Stewie appends its effect before this retail setter. Read the skill
		// name from the game's live actor values and keep all earlier lines.
		void __fastcall SetItemEffectText(Tile* tile, void*, UInt32 trait,
			const char* text, bool propagate)
		{
			std::string corrected;
			if (text && *text)
			{
				const std::string_view input(text);
				const auto lineStart = input.rfind('\n');
				const auto offset = lineStart == input.npos ? 0 : lineStart + 1;
				const auto line = input.substr(offset);
				for (int index = ActorValue::kAVCode_Barter; index <= ActorValue::kAVCode_Unarmed; ++index)
				{
					const auto skill = CdeclCall<const char*>(0x66E950, index);
					if (NormalizeSkillEffectLine(line, skill, corrected))
					{
						corrected.insert(0, input.substr(0, offset));
						text = corrected.c_str();
						break;
					}
				}
			}
			tile->SetValueString(trait, text, propagate);
		}

		int __cdecl CopyHudNotification(char* buffer, int capacity, const char* text)
		{
			// Some direct NVSE HUD producers bypass the retail message formatters.
			constexpr SIZE_T inventoryLabels[]{0x11D4E7C, 0x11D3DB4, 0x11D2A0C, 0x11D424C};
			std::string converted;
			for (const auto setting : inventoryLabels)
			{
				const auto label = ThisStdCall<const char*>(0x403DF0, reinterpret_cast<void*>(setting));
				if (NormalizeInventoryMessage(text, label, converted))
				{
					text = converted.c_str();
					break;
				}
			}
			return CdeclCall<int>(0x406D30, buffer, capacity, text);
		}

		// Each call retains the retail formatter, argument order, and buffer rules.
		// These are UI producers. Data loads and save serialization keep their bytes.
		const hook_site::RelCallSite kCompositionSites[] = {
			{ "Add container item", 0x482530, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Add container item", 0x48255E, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Transfer items", 0x4CEB41, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Transfer item", 0x4CEB6C, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Transfer items", 0x4CF0AE, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Transfer item", 0x4CF0DC, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Transfer items", 0x4CF4DB, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Transfer item", 0x4CF509, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Transfer items", 0x4CF75B, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Transfer item", 0x4CF789, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Transfer items", 0x4CFA75, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Transfer item", 0x4CFAA3, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Recover confiscated items", 0x4CB891, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Recover confiscated item", 0x4CB8BF, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Script remove items", 0x5B51AC, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Script remove item", 0x5B51D7, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Script equip item", 0x5D025B, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Script unequip item", 0x5D0468, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Crafting items", 0x728982, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Crafting item", 0x7289AD, kRetailStringFormat, &FormatGameString<const char*, const char*> },
			{ "Blackjack winnings", 0x7352BC, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*, const char*> },
			{ "Blackjack losses", 0x7351A2, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Roulette winnings", 0x7BD823, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*, const char*> },
			{ "Roulette losses", 0x7BD709, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "Slots winnings", 0x7C2FED, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*, const char*> },
			{ "Slots losses", 0x7C2ED3, kRetailStringFormat, &FormatGameString<int, const char*, const char*, const char*> },
			{ "HUD notification text copy", 0x7753D9, 0x406D30, &CopyHudNotification },
			{ "Save level and title", 0x7D4F94, kRetailStringFormat, &FormatGameString<const char*, int, const char*, const char*> },
			{ "Open container with key", 0x516F87, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Open door with key", 0x518530, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Chem withdrawal", 0x823F11, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Chem addiction", 0x82515A, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Attribute reduction", 0x82BFBC, 0xEC623A, &FormatAttributeReduction },
			{ "Inventory effect tile", 0x708C26, 0xA01350, &SetItemEffectText },
			{ "Chem effect expiry", 0x823F41, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Skill check name", 0x763A10, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Skill check dialogue choice", 0x763D2A, kRetailBufferFormat, &FormatGameBuffer<const char*, const char*> },
			{ "Perk level requirement", 0x5EBB33, kRetailBufferFormat, &FormatGameBuffer<const char*, const char*, int> },
			{ "Perk requirements heading", 0x5EBB55, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Alternative perk requirement", 0x5EBD4E, kRetailBufferFormat, &FormatGameBuffer<const char*, const char*, int, const char*> },
			{ "Perk skill requirement", 0x5EBDB6, kRetailBufferFormat, &FormatGameBuffer<const char*, const char*, int> },
			{ "Perk skill requirement", 0x5EBDFF, kRetailBufferFormat, &FormatGameBuffer<const char*, const char*, int> },
			{ "Prerequisite perk and rank", 0x5EBED1, kRetailBufferFormat, &FormatGameBuffer<const char*, int> },
			{ "Prerequisite perk", 0x5EBF04, kRetailBufferFormat, &FormatGameBuffer<const char*> },
			{ "Perk rank", 0x5EBFE0, kRetailBufferFormat, &FormatGameBuffer<const char*, int> },
			{ "Append prerequisite perk", 0x5EBF1B, kRetailBufferAppend, &AppendPrerequisite },
		};
	}

	void InstallUiTextCompositionHooks()
	{
		if (!ShouldConvertUTF8(AreMultibyteFontHooksInstalled()))
			return;
		InstallBookReadFormatter();
		InstallPerkDescriptionAppend();
		for (const auto& site : kCompositionSites)
		{
			if (site.IsExpected())
				WriteRelCall(site.callAddress, site.replacementTarget);
			else if (!site.IsInstalled())
				gLog.FormattedMessage("tnvse_ui_text: %s formatter unavailable at %08X",
					site.description, static_cast<UInt32>(site.callAddress));
		}
	}
}
