// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwScript.h"

#include "Misc/Char.h"
#include "Misc/Parse.h"

/* MWScript tokenization and tree dump. The parser further down follows the MWScript
   behavior documented in tools/tes3tool/mwscript.py.

   The text is the SCTX of a SCPT record or the BNAM of an INFO record, read as one byte per character
   (MwEsmString), which is what the Python reference decodes as latin-1: a byte of 0x80 or above is the
   character of that code point, never a UTF-8 sequence. */

namespace MwScript
{
	// A float as the shortest text that reads back as the same double, which is what Python repr of a
	// float is; Data/MwScript.h declares it, since the action log of World/MwScriptRunner.cpp writes
	// numbers the same way. The exponent is written without leading zeros, because C printf writes
	// 1e+030 where Python writes 1e+30, and an integral float keeps its .0, which Python repr has.
	FString FormatFloat(double Value)
	{
		/* The shortest text that reads back as the same double, in the shape Python's repr writes it
		   (_format_float of mwscript.py): fixed notation while the decimal exponent is in [-4, 16), scientific
		   outside it, and the exponent without leading zeros (C++ printf writes 1e+030 where Python writes
		   1e+30). `%.*g` alone is not enough: with one significant digit it puts 10.0 as "1e+01". */
		wchar_t Buffer[64];
		int32 Precision = 17;
		for (int32 P = 1; P <= 17; ++P)
		{
			FCString::Snprintf(Buffer, UE_ARRAY_COUNT(Buffer), TEXT("%.*g"), P, Value);
			if (FCString::Atod(Buffer) == Value)
			{
				Precision = P;
				break;
			}
		}
		// The decimal exponent of the value, read from the scientific form printf always writes.
		FCString::Snprintf(Buffer, UE_ARRAY_COUNT(Buffer), TEXT("%e"), Value);
		const FString Shape = Buffer;
		const int32 ShapeMark = Shape.Find(TEXT("e"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		const int32 Exponent = ShapeMark != INDEX_NONE ? FCString::Atoi(*Shape.Mid(ShapeMark + 1)) : 0;
		if (Exponent >= -4 && Exponent < 16)
		{
			FCString::Snprintf(Buffer, UE_ARRAY_COUNT(Buffer), TEXT("%.*f"),
				FMath::Max(0, Precision - 1 - Exponent), Value);
			FString Text = Buffer;
			if (!Text.Contains(TEXT(".")))
			{
				Text += TEXT(".0");
			}
			return Text;
		}
		FCString::Snprintf(Buffer, UE_ARRAY_COUNT(Buffer), TEXT("%.*e"), FMath::Max(0, Precision - 1), Value);
		FString Text = Buffer;
		const int32 ExponentMark = Text.Find(TEXT("e"), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		if (ExponentMark != INDEX_NONE)
		{
			const FString Digits = Text.Mid(ExponentMark + 1);
			const bool bNegative = Digits.StartsWith(TEXT("-"));
			FString Magnitude = (bNegative || Digits.StartsWith(TEXT("+"))) ? Digits.Mid(1) : Digits;
			while (Magnitude.Len() > 1 && Magnitude[0] == TEXT('0'))
			{
				Magnitude = Magnitude.Mid(1);
			}
			Text = Text.Left(ExponentMark) + FString(TEXT("e")) + (bNegative ? TEXT("-") : TEXT("+")) + Magnitude;
		}
		return Text;
	}

	namespace
	{
		// One character as text: the literal of a token, or one character of the dump's indent.
		FString ChrText(TCHAR Ch)
		{
			TCHAR Buffer[2] = { Ch, TEXT('\0') };
			return FString(Buffer);
		}

		// MultiChar::isAlpha of scanner.hpp: a letter of the code page the file is written in. The bytes of
		// 0x80 and above are letters too, which is what the Python reference does with `ord(ch) >= 0x80`.
		bool IsAlpha(TCHAR Ch)
		{
			return (Ch >= TEXT('a') && Ch <= TEXT('z')) || (Ch >= TEXT('A') && Ch <= TEXT('Z'))
				|| (static_cast<uint32>(Ch) >= 0x80);
		}

		bool IsDigit(TCHAR Ch) { return Ch >= TEXT('0') && Ch <= TEXT('9'); }

		// Scanner::isStringCharacter: letters, digits, '_', '`' and '\''.
		bool IsStringChar(TCHAR Ch) { return IsAlpha(Ch) || IsDigit(Ch) || Ch == TEXT('_') || Ch == TEXT('`') || Ch == TEXT('\''); }

		// MultiChar::isMinusSign: '-' and the 0x96 of the Windows code page.
		bool IsMinusSign(TCHAR Ch) { return Ch == TEXT('-') || Ch == TEXT('\x96'); }

		bool IsCoreKeyword(const FString& Name)
		{
			for (const TCHAR* Keyword : CoreKeywords)
			{
				if (Name == Keyword)
				{
					return true;
				}
			}
			return false;
		}

		// The number a name could be: mwscript.py's _number, which turns the "61" the scanner read as a name
		// back into a number. False when the text is not one.
		bool NameAsNumber(const FString& Text, bool& OutIsInt, int64& OutInt, double& OutFloat)
		{
			if (Text.IsEmpty())
			{
				return false;
			}
			for (const TCHAR Ch : Text)
			{
				if (!IsDigit(Ch) && Ch != TEXT('.') && Ch != TEXT('-') && Ch != TEXT('+'))
				{
					return false;
				}
			}
			// int(text) first, then float(text); a bare sign or a bare dot is neither.
			bool bAnyDigit = false, bDot = false, bOnlyDigits = true;
			for (int32 i = 0; i < Text.Len(); ++i)
			{
				const TCHAR Ch = Text[i];
				if (IsDigit(Ch))
				{
					bAnyDigit = true;
				}
				else if (Ch == TEXT('.'))
				{
					bDot = true;
				}
				else if (Ch != TEXT('-') && Ch != TEXT('+'))
				{
					return false;
				}
				else if (i != 0)
				{
					bOnlyDigits = false;	// int() takes a sign only in front
				}
			}
			if (!bAnyDigit)
			{
				return false;
			}
			if (!bDot && bOnlyDigits)
			{
				OutIsInt = true;
				OutInt = FCString::Atoi64(*Text);
				return true;
			}
			OutIsInt = false;
			OutFloat = FCString::Atod(*Text);
			return true;
		}

		// The precedence of ExprParser::getPriority: '(' 0, the comparisons 1, + and - 2, * and / 3, and
		// unary minus 4, which _Unary of the parser applies by itself.
		int32 Precedence(const FString& Special)
		{
			if (Special == TEXT("cmp_eq") || Special == TEXT("cmp_ne") || Special == TEXT("cmp_lt")
				|| Special == TEXT("cmp_le") || Special == TEXT("cmp_gt") || Special == TEXT("cmp_ge"))
			{
				return 1;
			}
			if (Special == TEXT("plus") || Special == TEXT("minus"))
			{
				return 2;
			}
			if (Special == TEXT("mult") || Special == TEXT("div"))
			{
				return 3;
			}
			return 0;
		}

		// Of the operators ExprParser::parseSpecial turns into a binary operator (exprparser.cpp:545-557)
		// only '*' and '/' are pushed before the end-of-argument check of exprparser.cpp:561-567; inside an
		// argument list, at parenthesis depth 0, '+', '-' and the comparisons end the current argument.
		bool ArgumentContinues(const FString& Special) { return Special == TEXT("mult") || Special == TEXT("div"); }

		// A field of a dump line: quoted when it could not stand alone on the line.
		FString FormatField(const FString& Text)
		{
			if (Text.IsEmpty() || Text.Contains(TEXT(" ")) || Text.Contains(TEXT("\t"))
				|| Text.Contains(TEXT("\r")) || Text.Contains(TEXT("\n")) || Text.Contains(TEXT("\""))
				|| Text.Contains(TEXT("\\")))
			{
				FString Escaped = Text;
				Escaped.ReplaceInline(TEXT("\\"), TEXT("\\\\"));
				Escaped.ReplaceInline(TEXT("\""), TEXT("\\\""));
				Escaped.ReplaceInline(TEXT("\t"), TEXT("\\t"));
				Escaped.ReplaceInline(TEXT("\r"), TEXT("\\r"));
				Escaped.ReplaceInline(TEXT("\n"), TEXT("\\n"));
				return FString(TEXT("\"")) + Escaped + TEXT("\"");
			}
			return Text;
		}
	}

	// --------------------------------------------------------------------------- extensions0.cpp

	/* Every registerFunction and registerInstruction of vendor/OpenMW-src/extensions0.cpp, plus the
	   families the C++ builds in loops (the attributes, dynamics, skills and magic effects of Stats, the
	   seven controls of Control). The same 504 names as the EXTENSIONS table of mwscript.py, which is that
	   file read out. */
	const FExtension Extensions[] = {
		{L"activate", L"i", L"", L"x", false},
		{L"additem", L"i", L"", L"clX", false},
		{L"addsoulgem", L"i", L"", L"ccX", false},
		{L"addspell", L"i", L"", L"cz", false},
		{L"addtolevcreature", L"i", L"", L"ccl", false},
		{L"addtolevitem", L"i", L"", L"ccl", false},
		{L"addtopic", L"i", L"", L"S", false},
		{L"aiactivate", L"i", L"", L"c/l", false},
		{L"aiescort", L"i", L"", L"cffff/l", false},
		{L"aiescortcell", L"i", L"", L"ccffff/l", false},
		{L"aifollow", L"i", L"", L"cffff/llllllll", false},
		{L"aifollowcell", L"i", L"", L"ccffff/l", false},
		{L"aitravel", L"i", L"", L"fff/lx", false},
		{L"aiwander", L"i", L"", L"fff/llllllllll", false},
		{L"bc", L"i", L"", L"/S", false},
		{L"becomewerewolf", L"i", L"", L"", false},
		{L"betacomment", L"i", L"", L"/S", false},
		{L"cast", L"i", L"", L"SS", false},
		{L"cellchanged", L"f", L"l", L"", false},
		{L"centeroncell", L"i", L"", L"S", false},
		{L"centeronexterior", L"i", L"", L"ll", false},
		{L"changeweather", L"i", L"", L"Sl", false},
		{L"choice", L"i", L"", L"j/SlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSlSl", false},
		{L"clearforcejump", L"i", L"", L"", false},
		{L"clearforcemovejump", L"i", L"", L"", false},
		{L"clearforcerun", L"i", L"", L"", false},
		{L"clearforcesneak", L"i", L"", L"", false},
		{L"clearinfoactor", L"i", L"", L"", false},
		{L"coc", L"i", L"", L"S", false},
		{L"coe", L"i", L"", L"ll", false},
		{L"disable", L"i", L"", L"x", false},
		{L"disablelevitation", L"i", L"", L"", false},
		{L"disableplayercontrols", L"i", L"", L"", false},
		{L"disableplayerfighting", L"i", L"", L"", false},
		{L"disableplayerjumping", L"i", L"", L"", false},
		{L"disableplayerlooking", L"i", L"", L"", false},
		{L"disableplayermagic", L"i", L"", L"", false},
		{L"disableplayerviewswitch", L"i", L"", L"", false},
		{L"disableteleporting", L"i", L"", L"", false},
		{L"disablevanitymode", L"i", L"", L"", false},
		{L"dontsaveobject", L"i", L"", L"", false},
		{L"drop", L"i", L"", L"cl", false},
		{L"dropsoulgem", L"i", L"", L"c", false},
		{L"enable", L"i", L"", L"x", false},
		{L"enablebirthmenu", L"i", L"", L"", false},
		{L"enableclassmenu", L"i", L"", L"", false},
		{L"enableinventorymenu", L"i", L"", L"", false},
		{L"enablelevelupmenu", L"i", L"", L"", false},
		{L"enablelevitation", L"i", L"", L"", false},
		{L"enablemagicmenu", L"i", L"", L"", false},
		{L"enablemapmenu", L"i", L"", L"", false},
		{L"enablenamemenu", L"i", L"", L"", false},
		{L"enableplayercontrols", L"i", L"", L"", false},
		{L"enableplayerfighting", L"i", L"", L"", false},
		{L"enableplayerjumping", L"i", L"", L"", false},
		{L"enableplayerlooking", L"i", L"", L"", false},
		{L"enableplayermagic", L"i", L"", L"", false},
		{L"enableplayerviewswitch", L"i", L"", L"", false},
		{L"enableracemenu", L"i", L"", L"", false},
		{L"enablerest", L"i", L"", L"", false},
		{L"enablestatreviewmenu", L"i", L"", L"", false},
		{L"enablestatsmenu", L"i", L"", L"", false},
		{L"enableteleporting", L"i", L"", L"", false},
		{L"enablevanitymode", L"i", L"", L"", false},
		{L"equip", L"i", L"", L"cX", false},
		{L"explodespell", L"i", L"", L"S", false},
		{L"face", L"i", L"", L"ffX", false},
		{L"fadein", L"i", L"", L"f", false},
		{L"fadeout", L"i", L"", L"f", false},
		{L"fadeto", L"i", L"", L"ff", false},
		{L"fall", L"i", L"", L"", false},
		{L"fillmap", L"i", L"", L"", false},
		{L"fixme", L"i", L"", L"", false},
		{L"forcegreeting", L"i", L"", L"z", false},
		{L"forcejump", L"i", L"", L"", false},
		{L"forcemovejump", L"i", L"", L"", false},
		{L"forcerun", L"i", L"", L"", false},
		{L"forcesneak", L"i", L"", L"", false},
		{L"getacrobatics", L"f", L"f", L"", false},
		{L"getagility", L"f", L"f", L"", false},
		{L"getaipackagedone", L"f", L"l", L"", false},
		{L"getalarm", L"f", L"l", L"", false},
		{L"getalchemy", L"f", L"f", L"", false},
		{L"getalteration", L"f", L"f", L"", false},
		{L"getangle", L"f", L"f", L"c", false},
		{L"getarmorbonus", L"f", L"l", L"", false},
		{L"getarmorer", L"f", L"f", L"", false},
		{L"getarmortype", L"f", L"l", L"l", false},
		{L"getathletics", L"f", L"f", L"", false},
		{L"getattackbonus", L"f", L"l", L"", false},
		{L"getattacked", L"f", L"l", L"", false},
		{L"getaxe", L"f", L"f", L"", false},
		{L"getblightdisease", L"f", L"l", L"", false},
		{L"getblindness", L"f", L"l", L"", false},
		{L"getblock", L"f", L"f", L"", false},
		{L"getbluntweapon", L"f", L"f", L"", false},
		{L"getbuttonpressed", L"f", L"l", L"", false},
		{L"getcastpenalty", L"f", L"l", L"", false},
		{L"getchameleon", L"f", L"l", L"", false},
		{L"getcollidingactor", L"f", L"l", L"", false},
		{L"getcollidingpc", L"f", L"l", L"", false},
		{L"getcommondisease", L"f", L"l", L"", false},
		{L"getconjuration", L"f", L"f", L"", false},
		{L"getcurrentaipackage", L"f", L"l", L"", false},
		{L"getcurrenttime", L"f", L"f", L"", false},
		{L"getcurrentweather", L"f", L"l", L"", false},
		{L"getdeadcount", L"f", L"l", L"c", false},
		{L"getdefendbonus", L"f", L"l", L"", false},
		{L"getdestruction", L"f", L"f", L"", false},
		{L"getdetected", L"f", L"l", L"c", false},
		{L"getdisabled", L"f", L"l", L"x", false},
		{L"getdisposition", L"f", L"l", L"", false},
		{L"getdistance", L"f", L"f", L"c", false},
		{L"geteffect", L"f", L"l", L"S", false},
		{L"getenchant", L"f", L"f", L"", false},
		{L"getendurance", L"f", L"f", L"", false},
		{L"getfactionreaction", L"f", L"l", L"ccX", false},
		{L"getfatigue", L"f", L"f", L"x", false},
		{L"getfatiguegetratio", L"f", L"f", L"", false},
		{L"getfight", L"f", L"l", L"", false},
		{L"getflee", L"f", L"l", L"", false},
		{L"getflying", L"f", L"l", L"", false},
		{L"getforcejump", L"f", L"l", L"", false},
		{L"getforcemovejump", L"f", L"l", L"", false},
		{L"getforcerun", L"f", L"l", L"", false},
		{L"getforcesneak", L"f", L"l", L"", false},
		{L"gethandtohand", L"f", L"f", L"", false},
		{L"gethealth", L"f", L"f", L"x", false},
		{L"gethealthgetratio", L"f", L"f", L"", false},
		{L"getheavyarmor", L"f", L"f", L"", false},
		{L"gethello", L"f", L"l", L"", false},
		{L"getillusion", L"f", L"f", L"", false},
		{L"getintelligence", L"f", L"f", L"", false},
		{L"getinterior", L"f", L"l", L"", false},
		{L"getinvisible", L"f", L"l", L"", false},
		{L"getitemcount", L"f", L"l", L"cX", false},
		{L"getjournalindex", L"f", L"l", L"c", false},
		{L"getlevel", L"f", L"l", L"", false},
		{L"getlightarmor", L"f", L"f", L"", false},
		{L"getlineofsight", L"f", L"l", L"c", false},
		{L"getlocked", L"f", L"l", L"", false},
		{L"getlongblade", L"f", L"f", L"", false},
		{L"getlos", L"f", L"l", L"c", false},
		{L"getluck", L"f", L"f", L"", false},
		{L"getmagicka", L"f", L"f", L"x", false},
		{L"getmagickagetratio", L"f", L"f", L"", false},
		{L"getmarksman", L"f", L"f", L"", false},
		{L"getmasserphase", L"f", L"l", L"", false},
		{L"getmediumarmor", L"f", L"f", L"", false},
		{L"getmercantile", L"f", L"f", L"", false},
		{L"getmysticism", L"f", L"f", L"", false},
		{L"getparalysis", L"f", L"l", L"", false},
		{L"getpccell", L"f", L"l", L"c", false},
		{L"getpccrimelevel", L"f", L"f", L"", false},
		{L"getpcfacrep", L"f", L"l", L"/c", false},
		{L"getpcinjail", L"f", L"l", L"", false},
		{L"getpcjumping", L"f", L"l", L"", false},
		{L"getpcrank", L"f", L"l", L"/S", false},
		{L"getpcrunning", L"f", L"l", L"", false},
		{L"getpcsleep", L"f", L"l", L"", false},
		{L"getpcsneaking", L"f", L"l", L"", false},
		{L"getpctraveling", L"f", L"l", L"", false},
		{L"getpersonality", L"f", L"f", L"", false},
		{L"getplayercontrolsdisabled", L"f", L"l", L"", false},
		{L"getplayerfightingdisabled", L"f", L"l", L"", false},
		{L"getplayerjumpingdisabled", L"f", L"l", L"", false},
		{L"getplayerlookingdisabled", L"f", L"l", L"", false},
		{L"getplayermagicdisabled", L"f", L"l", L"", false},
		{L"getplayerviewswitchdisabled", L"f", L"l", L"", false},
		{L"getpos", L"f", L"f", L"c", false},
		{L"getrace", L"f", L"l", L"c", false},
		{L"getreputation", L"f", L"l", L"", false},
		{L"getresistblight", L"f", L"l", L"", false},
		{L"getresistcorprus", L"f", L"l", L"", false},
		{L"getresistdisease", L"f", L"l", L"", false},
		{L"getresistfire", L"f", L"l", L"", false},
		{L"getresistfrost", L"f", L"l", L"", false},
		{L"getresistmagicka", L"f", L"l", L"", false},
		{L"getresistnormalweapons", L"f", L"l", L"", false},
		{L"getresistparalysis", L"f", L"l", L"", false},
		{L"getresistpoison", L"f", L"l", L"", false},
		{L"getresistshock", L"f", L"l", L"", false},
		{L"getrestoration", L"f", L"f", L"", false},
		{L"getscale", L"f", L"f", L"", false},
		{L"getsecondspassed", L"f", L"f", L"", false},
		{L"getsecundaphase", L"f", L"l", L"", false},
		{L"getsecurity", L"f", L"f", L"", false},
		{L"getshortblade", L"f", L"f", L"", false},
		{L"getsilence", L"f", L"l", L"", false},
		{L"getsneak", L"f", L"f", L"", false},
		{L"getsoundplaying", L"f", L"l", L"c", false},
		{L"getspear", L"f", L"f", L"", false},
		{L"getspeechcraft", L"f", L"f", L"", false},
		{L"getspeed", L"f", L"f", L"", false},
		{L"getspell", L"f", L"l", L"c", false},
		{L"getspelleffects", L"f", L"l", L"c", false},
		{L"getspellreadied", L"f", L"l", L"", false},
		{L"getsquareroot", L"f", L"f", L"f", false},
		{L"getstandingactor", L"f", L"l", L"", false},
		{L"getstandingpc", L"f", L"l", L"", false},
		{L"getstartingangle", L"f", L"f", L"c", false},
		{L"getstartingpos", L"f", L"f", L"c", false},
		{L"getstat", L"f", L"l", L"c", false},
		{L"getstrength", L"f", L"f", L"", false},
		{L"getsuperjump", L"f", L"l", L"", false},
		{L"getswimspeed", L"f", L"l", L"", false},
		{L"gettarget", L"f", L"l", L"c", false},
		{L"getunarmored", L"f", L"f", L"", false},
		{L"getvanitymodedisabled", L"f", L"l", L"", false},
		{L"getwaterbreathing", L"f", L"l", L"", false},
		{L"getwaterlevel", L"f", L"f", L"", false},
		{L"getwaterwalking", L"f", L"l", L"", false},
		{L"getweapondrawn", L"f", L"l", L"", false},
		{L"getweapontype", L"f", L"l", L"", false},
		{L"getwerewolfkills", L"f", L"l", L"", false},
		{L"getwillpower", L"f", L"f", L"", false},
		{L"getwindspeed", L"f", L"f", L"", false},
		{L"goodbye", L"i", L"", L"", false},
		{L"gotojail", L"i", L"", L"", false},
		{L"hasitemequipped", L"f", L"l", L"c", false},
		{L"hassoulgem", L"f", L"l", L"c", false},
		{L"help", L"i", L"", L"", false},
		{L"hitattemptonme", L"f", L"l", L"S", false},
		{L"hitonme", L"f", L"l", L"S", false},
		{L"hurtcollidingactor", L"i", L"", L"f", false},
		{L"hurtstandingactor", L"i", L"", L"f", false},
		{L"iswerewolf", L"f", L"l", L"", false},
		{L"journal", L"i", L"", L"cl", false},
		{L"lock", L"i", L"", L"/l", false},
		{L"loopgroup", L"i", L"", L"cl/l", false},
		{L"lowerrank", L"i", L"", L"x", false},
		{L"menumode", L"f", L"l", L"", false},
		{L"menutest", L"i", L"", L"/l", false},
		{L"modacrobatics", L"i", L"", L"f", false},
		{L"modagility", L"i", L"", L"f", false},
		{L"modalarm", L"i", L"", L"l", false},
		{L"modalchemy", L"i", L"", L"f", false},
		{L"modalteration", L"i", L"", L"f", false},
		{L"modarmorbonus", L"i", L"", L"l", false},
		{L"modarmorer", L"i", L"", L"f", false},
		{L"modathletics", L"i", L"", L"f", false},
		{L"modattackbonus", L"i", L"", L"l", false},
		{L"modaxe", L"i", L"", L"f", false},
		{L"modblindness", L"i", L"", L"l", false},
		{L"modblock", L"i", L"", L"f", false},
		{L"modbluntweapon", L"i", L"", L"f", false},
		{L"modcastpenalty", L"i", L"", L"l", false},
		{L"modchameleon", L"i", L"", L"l", false},
		{L"modconjuration", L"i", L"", L"f", false},
		{L"modcurrentfatigue", L"i", L"", L"f", false},
		{L"modcurrenthealth", L"i", L"", L"f", false},
		{L"modcurrentmagicka", L"i", L"", L"f", false},
		{L"moddefendbonus", L"i", L"", L"l", false},
		{L"moddestruction", L"i", L"", L"f", false},
		{L"moddisposition", L"i", L"", L"l", false},
		{L"modenchant", L"i", L"", L"f", false},
		{L"modendurance", L"i", L"", L"f", false},
		{L"modfactionreaction", L"i", L"", L"ccl", false},
		{L"modfatigue", L"i", L"", L"f", false},
		{L"modfight", L"i", L"", L"l", false},
		{L"modflee", L"i", L"", L"l", false},
		{L"modflying", L"i", L"", L"l", false},
		{L"modhandtohand", L"i", L"", L"f", false},
		{L"modhealth", L"i", L"", L"f", false},
		{L"modheavyarmor", L"i", L"", L"f", false},
		{L"modhello", L"i", L"", L"l", false},
		{L"modillusion", L"i", L"", L"f", false},
		{L"modintelligence", L"i", L"", L"f", false},
		{L"modinvisible", L"i", L"", L"l", false},
		{L"modlightarmor", L"i", L"", L"f", false},
		{L"modlongblade", L"i", L"", L"f", false},
		{L"modluck", L"i", L"", L"f", false},
		{L"modmagicka", L"i", L"", L"f", false},
		{L"modmarksman", L"i", L"", L"f", false},
		{L"modmediumarmor", L"i", L"", L"f", false},
		{L"modmercantile", L"i", L"", L"f", false},
		{L"modmysticism", L"i", L"", L"f", false},
		{L"modparalysis", L"i", L"", L"l", false},
		{L"modpccrimelevel", L"i", L"", L"f", false},
		{L"modpcfacrep", L"i", L"", L"l/c", false},
		{L"modpersonality", L"i", L"", L"f", false},
		{L"modregion", L"i", L"", L"S/llllllllllX", false},
		{L"modreputation", L"i", L"", L"l", false},
		{L"modresistblight", L"i", L"", L"l", false},
		{L"modresistcorprus", L"i", L"", L"l", false},
		{L"modresistdisease", L"i", L"", L"l", false},
		{L"modresistfire", L"i", L"", L"l", false},
		{L"modresistfrost", L"i", L"", L"l", false},
		{L"modresistmagicka", L"i", L"", L"l", false},
		{L"modresistnormalweapons", L"i", L"", L"l", false},
		{L"modresistparalysis", L"i", L"", L"l", false},
		{L"modresistpoison", L"i", L"", L"l", false},
		{L"modresistshock", L"i", L"", L"l", false},
		{L"modrestoration", L"i", L"", L"f", false},
		{L"modscale", L"i", L"", L"f", false},
		{L"modsecurity", L"i", L"", L"f", false},
		{L"modshortblade", L"i", L"", L"f", false},
		{L"modsilence", L"i", L"", L"l", false},
		{L"modsneak", L"i", L"", L"f", false},
		{L"modspear", L"i", L"", L"f", false},
		{L"modspeechcraft", L"i", L"", L"f", false},
		{L"modspeed", L"i", L"", L"f", false},
		{L"modstrength", L"i", L"", L"f", false},
		{L"modsuperjump", L"i", L"", L"l", false},
		{L"modswimspeed", L"i", L"", L"l", false},
		{L"modunarmored", L"i", L"", L"f", false},
		{L"modwaterbreathing", L"i", L"", L"l", false},
		{L"modwaterlevel", L"i", L"", L"f", false},
		{L"modwaterwalking", L"i", L"", L"l", false},
		{L"modwillpower", L"i", L"", L"f", false},
		{L"move", L"i", L"", L"cf", false},
		{L"moveworld", L"i", L"", L"cf", false},
		{L"onactivate", L"f", L"l", L"", false},
		{L"ondeath", L"f", L"l", L"", false},
		{L"onknockout", L"f", L"l", L"", false},
		{L"onmurder", L"f", L"l", L"", false},
		{L"ori", L"i", L"", L"/S", false},
		{L"payfine", L"i", L"", L"", false},
		{L"payfinethief", L"i", L"", L"", false},
		{L"pcclearexpelled", L"i", L"", L"/S", false},
		{L"pcexpell", L"i", L"", L"/S", false},
		{L"pcexpelled", L"f", L"l", L"/S", false},
		{L"pcforce1stperson", L"i", L"", L"", false},
		{L"pcforce3rdperson", L"i", L"", L"", false},
		{L"pcget3rdperson", L"f", L"l", L"", false},
		{L"pcjoinfaction", L"i", L"", L"/S", false},
		{L"pclowerrank", L"i", L"", L"/S", false},
		{L"pcraiserank", L"i", L"", L"/S", false},
		{L"placeatme", L"i", L"", L"clflX", false},
		{L"placeatpc", L"i", L"", L"clflX", false},
		{L"placeitem", L"i", L"", L"cffffX", false},
		{L"placeitemcell", L"i", L"", L"ccffffX", false},
		{L"playbink", L"i", L"", L"Sl", false},
		{L"playgroup", L"i", L"", L"c/l", false},
		{L"playloopsound3d", L"i", L"", L"cXX", false},
		{L"playloopsound3dvp", L"i", L"", L"cff", false},
		{L"playsound", L"i", L"", L"cXX", false},
		{L"playsound3d", L"i", L"", L"cXX", false},
		{L"playsound3dvp", L"i", L"", L"cff", false},
		{L"playsoundvp", L"i", L"", L"cff", false},
		{L"position", L"i", L"", L"ffffz", false},
		{L"positioncell", L"i", L"", L"ffffczz", false},
		{L"ra", L"i", L"", L"", false},
		{L"raiserank", L"i", L"", L"x", false},
		{L"random", L"f", L"f", L"l", false},
		{L"reloadlua", L"i", L"", L"", false},
		{L"removeeffects", L"i", L"", L"l", false},
		{L"removefromlevcreature", L"i", L"", L"ccl", false},
		{L"removefromlevitem", L"i", L"", L"ccl", false},
		{L"removeitem", L"i", L"", L"clX", false},
		{L"removesoulgem", L"i", L"", L"c/l", false},
		{L"removespell", L"i", L"", L"cz", false},
		{L"removespelleffects", L"i", L"", L"c", false},
		{L"repairedonme", L"f", L"l", L"S", false},
		{L"resetactors", L"i", L"", L"", false},
		{L"resurrect", L"i", L"", L"", false},
		{L"rotate", L"i", L"", L"cf", false},
		{L"rotateworld", L"i", L"", L"cf", false},
		{L"samefaction", L"f", L"l", L"", false},
		{L"say", L"i", L"", L"SS", false},
		{L"saydone", L"f", L"l", L"", false},
		{L"scriptrunning", L"f", L"l", L"c", false},
		{L"setacrobatics", L"i", L"", L"f", false},
		{L"setagility", L"i", L"", L"f", false},
		{L"setalarm", L"i", L"", L"l", false},
		{L"setalchemy", L"i", L"", L"f", false},
		{L"setalteration", L"i", L"", L"f", false},
		{L"setangle", L"i", L"", L"cf", false},
		{L"setarmorbonus", L"i", L"", L"l", false},
		{L"setarmorer", L"i", L"", L"f", false},
		{L"setathletics", L"i", L"", L"f", false},
		{L"setatstart", L"i", L"", L"", false},
		{L"setattackbonus", L"i", L"", L"l", false},
		{L"setaxe", L"i", L"", L"f", false},
		{L"setblindness", L"i", L"", L"l", false},
		{L"setblock", L"i", L"", L"f", false},
		{L"setbluntweapon", L"i", L"", L"f", false},
		{L"setcastpenalty", L"i", L"", L"l", false},
		{L"setchameleon", L"i", L"", L"l", false},
		{L"setconjuration", L"i", L"", L"f", false},
		{L"setdefendbonus", L"i", L"", L"l", false},
		{L"setdelete", L"i", L"", L"l", false},
		{L"setdestruction", L"i", L"", L"f", false},
		{L"setdisposition", L"i", L"", L"l", false},
		{L"setenchant", L"i", L"", L"f", false},
		{L"setendurance", L"i", L"", L"f", false},
		{L"setfactionreaction", L"i", L"", L"ccl", false},
		{L"setfatigue", L"i", L"", L"f", false},
		{L"setfight", L"i", L"", L"l", false},
		{L"setflee", L"i", L"", L"l", false},
		{L"setflying", L"i", L"", L"l", false},
		{L"sethandtohand", L"i", L"", L"f", false},
		{L"sethealth", L"i", L"", L"f", false},
		{L"setheavyarmor", L"i", L"", L"f", false},
		{L"sethello", L"i", L"", L"l", false},
		{L"setillusion", L"i", L"", L"f", false},
		{L"setintelligence", L"i", L"", L"f", false},
		{L"setinvisible", L"i", L"", L"l", false},
		{L"setjournalindex", L"i", L"", L"cl", false},
		{L"setlevel", L"i", L"", L"l", false},
		{L"setlightarmor", L"i", L"", L"f", false},
		{L"setlongblade", L"i", L"", L"f", false},
		{L"setluck", L"i", L"", L"f", false},
		{L"setmagicka", L"i", L"", L"f", false},
		{L"setmarksman", L"i", L"", L"f", false},
		{L"setmediumarmor", L"i", L"", L"f", false},
		{L"setmercantile", L"i", L"", L"f", false},
		{L"setmysticism", L"i", L"", L"f", false},
		{L"setnavmeshnumber", L"i", L"", L"l", false},
		{L"setparalysis", L"i", L"", L"l", false},
		{L"setpccrimelevel", L"i", L"", L"f", false},
		{L"setpcfacrep", L"i", L"", L"l/c", false},
		{L"setpersonality", L"i", L"", L"f", false},
		{L"setpos", L"i", L"", L"cf", false},
		{L"setreputation", L"i", L"", L"l", false},
		{L"setresistblight", L"i", L"", L"l", false},
		{L"setresistcorprus", L"i", L"", L"l", false},
		{L"setresistdisease", L"i", L"", L"l", false},
		{L"setresistfire", L"i", L"", L"l", false},
		{L"setresistfrost", L"i", L"", L"l", false},
		{L"setresistmagicka", L"i", L"", L"l", false},
		{L"setresistnormalweapons", L"i", L"", L"l", false},
		{L"setresistparalysis", L"i", L"", L"l", false},
		{L"setresistpoison", L"i", L"", L"l", false},
		{L"setresistshock", L"i", L"", L"l", false},
		{L"setrestoration", L"i", L"", L"f", false},
		{L"setscale", L"i", L"", L"f", false},
		{L"setsecurity", L"i", L"", L"f", false},
		{L"setshortblade", L"i", L"", L"f", false},
		{L"setsilence", L"i", L"", L"l", false},
		{L"setsneak", L"i", L"", L"f", false},
		{L"setspear", L"i", L"", L"f", false},
		{L"setspeechcraft", L"i", L"", L"f", false},
		{L"setspeed", L"i", L"", L"f", false},
		{L"setstrength", L"i", L"", L"f", false},
		{L"setsuperjump", L"i", L"", L"l", false},
		{L"setswimspeed", L"i", L"", L"l", false},
		{L"setunarmored", L"i", L"", L"f", false},
		{L"setwaterbreathing", L"i", L"", L"l", false},
		{L"setwaterlevel", L"i", L"", L"f", false},
		{L"setwaterwalking", L"i", L"", L"l", false},
		{L"setwerewolfacrobatics", L"i", L"", L"", false},
		{L"setwillpower", L"i", L"", L"f", false},
		{L"show", L"i", L"", L"c", false},
		{L"showmap", L"i", L"", L"Sxxxx", false},
		{L"showrestmenu", L"i", L"", L"", false},
		{L"showscenegraph", L"i", L"", L"/l", false},
		{L"showvars", L"i", L"", L"", false},
		{L"skipanim", L"i", L"", L"", false},
		{L"ssg", L"i", L"", L"/l", false},
		{L"startcombat", L"i", L"", L"c", false},
		{L"startscript", L"i", L"", L"c", false},
		{L"stopcombat", L"i", L"", L"x", false},
		{L"stopscript", L"i", L"", L"c", false},
		{L"stopsound", L"i", L"", L"cXX", false},
		{L"streammusic", L"i", L"", L"S", false},
		{L"sv", L"i", L"", L"", false},
		{L"tai", L"i", L"", L"", false},
		{L"tap", L"i", L"", L"", false},
		{L"tb", L"i", L"", L"", false},
		{L"tcb", L"i", L"", L"", false},
		{L"tcg", L"i", L"", L"", false},
		{L"tcl", L"i", L"", L"", false},
		{L"testcells", L"i", L"", L"", false},
		{L"testinteriorcells", L"i", L"", L"", false},
		{L"tfh", L"i", L"", L"", false},
		{L"tfow", L"i", L"", L"", false},
		{L"tgm", L"i", L"", L"", false},
		{L"tm", L"i", L"", L"", false},
		{L"toggleactorspaths", L"i", L"", L"", false},
		{L"toggleai", L"i", L"", L"", false},
		{L"toggleborders", L"i", L"", L"", false},
		{L"togglecollision", L"i", L"", L"", false},
		{L"togglecollisionboxes", L"i", L"", L"", false},
		{L"togglecollisiongrid", L"i", L"", L"", false},
		{L"togglefogofwar", L"i", L"", L"", false},
		{L"togglefullhelp", L"i", L"", L"", false},
		{L"togglegodmode", L"i", L"", L"", false},
		{L"togglemenus", L"i", L"", L"", false},
		{L"togglenavmesh", L"i", L"", L"", false},
		{L"togglepathgrid", L"i", L"", L"", false},
		{L"togglerecastmesh", L"i", L"", L"", false},
		{L"togglescripts", L"i", L"", L"", false},
		{L"togglesky", L"i", L"", L"", false},
		{L"togglevanitymode", L"i", L"", L"", false},
		{L"togglewater", L"i", L"", L"", false},
		{L"togglewireframe", L"i", L"", L"", false},
		{L"toggleworld", L"i", L"", L"", false},
		{L"tpg", L"i", L"", L"", false},
		{L"ts", L"i", L"", L"", false},
		{L"turnmoonred", L"i", L"", L"", false},
		{L"turnmoonwhite", L"i", L"", L"", false},
		{L"tvm", L"i", L"", L"", false},
		{L"tw", L"i", L"", L"", false},
		{L"twa", L"i", L"", L"", false},
		{L"twf", L"i", L"", L"", false},
		{L"undowerewolf", L"i", L"", L"", false},
		{L"unlock", L"i", L"", L"", false},
		{L"user1", L"i", L"", L"", true},
		{L"user2", L"i", L"", L"", true},
		{L"user3", L"i", L"", L"", true},
		{L"user4", L"i", L"", L"", true},
		{L"wakeuppc", L"i", L"", L"", false},
		{L"xbox", L"f", L"l", L"", false},
	};

	const TMap<FString, FExtension>& ExtensionMap()
	{
		static const TMap<FString, FExtension> Map = []
		{
			TMap<FString, FExtension> Out;
			for (const FExtension& Entry : Extensions)
			{
				Out.Add(FString(Entry.Name).ToLower(), Entry);
			}
			return Out;
		}();
		return Map;
	}

	const FExtension* FindExtension(const FString& Name)
	{
		return ExtensionMap().Find(Name.ToLower());
	}

	// --------------------------------------------------------------------------- the scanner

	FScanner::FScanner(const FString& InText)
	{
		// Scanner.__init__ of mwscript.py: the file may use \r\n or \r, and the scanner sees \n.
		Text = InText;
		Text.ReplaceInline(TEXT("\r\n"), TEXT("\n"));
		Text.ReplaceInline(TEXT("\r"), TEXT("\n"));
	}

	TCHAR FScanner::Get()
	{
		if (Pos >= Text.Len())
		{
			return 0;
		}
		const TCHAR Ch = Text[Pos++];
		if (Ch == TEXT('\n'))
		{
			++LineNumber;
			Column = 0;
		}
		else
		{
			++Column;
		}
		return Ch;
	}

	void FScanner::Putback()
	{
		if (Pos > 0)
		{
			--Pos;
			const TCHAR Ch = Text[Pos];
			if (Ch == TEXT('\n'))
			{
				--LineNumber;
				Column = 0;
			}
			else
			{
				Column = FMath::Max(0, Column - 1);
			}
		}
	}

	TCHAR FScanner::Peek()
	{
		return Pos < Text.Len() ? Text[Pos] : 0;
	}

	void FScanner::Warn(const TCHAR* Cause, int32 AtLine, const FString& Text_)
	{
		FNotice Notice;
		Notice.Cause = Cause;
		Notice.Line = AtLine;
		Notice.Text = Text_;
		Warnings.Add(Notice);
	}

	void FScanner::Fail(const TCHAR* Cause, int32 AtLine, const FString& Text_)
	{
		if (!bError)
		{
			bError = true;
			Error.Cause = Cause;
			Error.Line = AtLine;
			Error.Text = Text_;
		}
	}

	FToken FScanner::MakeToken(const TCHAR* Kind, const FString& Value, const FString& Literal)
	{
		FToken Token;
		Token.Kind = Kind;
		Token.Value = Value;
		Token.Literal = Literal.IsEmpty() ? Value : Literal;
		Token.Line = LineNumber;
		Token.Col = Column;
		return Token;
	}

	void FScanner::Unget(const FToken& Token)
	{
		ensureMsgf(!bHasPutback, TEXT("the scanner already holds the token it put back: %s"), *PutbackToken.Literal);
		PutbackToken = Token;
		bHasPutback = true;
	}

	bool FScanner::Next(FToken& OutToken)
	{
		if (bError)
		{
			return false;
		}
		if (bHasPutback)
		{
			OutToken = PutbackToken;
			bHasPutback = false;
			return true;
		}
		for (;;)
		{
			const TCHAR Ch = Get();
			if (Ch == 0)
			{
				return false;
			}
			if (Ch == TEXT(';'))
			{
				// A ';' comment up to the newline, which is put back: the newline still ends the line.
				for (;;)
				{
					const TCHAR C = Get();
					if (C == 0)
					{
						break;
					}
					if (C == TEXT('\n'))
					{
						Putback();
						break;
					}
				}
				continue;
			}
			if (Ch == TEXT(' ') || Ch == TEXT('\t') || Ch == TEXT(':') || Ch == TEXT(','))
			{
				// ':' is whitespace ("treat : as a whitespace :("), and so is ',': MultiChar::isWhitespace
				// of scanner.hpp takes ' ', '\t' and ','.
				continue;
			}
			if (Ch == TEXT('\n'))
			{
				// The newline goes through scanSpecial in scanner.cpp, which clears mExpectName.
				bExpectName = false;
				OutToken = MakeToken(TEXT("newline"), TEXT("newline"));
				return true;
			}
			if (IsAlpha(Ch) || Ch == TEXT('_') || Ch == TEXT('"'))
			{
				return ScanName(Ch, FString(), false, OutToken);
			}
			if (IsDigit(Ch))
			{
				return bExpectName ? ScanName(Ch, FString(), false, OutToken) : ScanNumber(Ch, OutToken);
			}
			if (ScanSpecial(Ch, OutToken))
			{
				return true;
			}
			return false;
		}
	}

	bool FScanner::ScanQuoted(const FString& Name, FString& OutName)
	{
		FString Body;
		while (true)
		{
			const TCHAR Ch = Peek();
			if (Ch == 0)
			{
				return false;
			}
			if (Ch == TEXT('\n'))
			{
				Get(); // the newline is consumed in either case
				if (!bIgnoreNewline)
				{
					return false;
				}
				Warn(TEXT("string_contains_newline"), LineNumber);
				Body.AppendChar(Ch);
				continue;
			}
			Get();
			Body.AppendChar(Ch);
			if (Ch == TEXT('"'))
			{
				OutName = Name + Body;
				return true;
			}
		}
	}

	bool FScanner::ScanName(TCHAR Ch, const FString& Start, bool bTolerant, FToken& OutToken)
	{
		if (Ch == 0)
		{
			return NameToken(Start, OutToken);
		}
		const bool bExtra = bTolerant || bTolerantNames;
		FString Name = Start;
		Name.AppendChar(Ch);
		if (Ch == TEXT('"'))
		{
			FString Quoted;
			if (!ScanQuoted(Name, Quoted))
			{
				Fail(TEXT("incomplete_string"), LineNumber, Name);
				return false;
			}
			return NameToken(Quoted, OutToken);
		}
		while (true)
		{
			const TCHAR Next = Peek();
			if (Next == 0)
			{
				break; // EOF terminates even in tolerant mode
			}
			if (IsStringChar(Next) ||
				(bExtra && (Next == TEXT('.') || IsMinusSign(Next))))
			{
				Name.AppendChar(Get());
			}
			else
			{
				break; // leave the offending character for the next token
			}
		}
		return NameToken(Name, OutToken);
	}

	bool FScanner::NameToken(const FString& Name, FToken& OutToken)
	{
		FString Value = Name;
		const bool bQuoted = Name.Len() >= 2 && Name[0] == TEXT('"')
			&& Name[Name.Len() - 1] == TEXT('"');
		if (bQuoted)
		{
			if (bStrictKeywords)
			{
				OutToken = MakeToken(TEXT("name"), Name.Mid(1, Name.Len() - 2), Name);
				return true;
			}
			Value = Name.Mid(1, Name.Len() - 2);
		}
		const FString Lowered = Value.ToLower();
		if (IsCoreKeyword(Lowered))
		{
			bIgnoreNewline = (Lowered == TEXT("messagebox"));
			OutToken = MakeToken(TEXT("keyword"), Lowered, Value);
			return true;
		}
		if (FindExtension(Lowered) != nullptr)
		{
			OutToken = MakeToken(TEXT("keyword"), Lowered, Value);
			return true;
		}
		OutToken = MakeToken(TEXT("name"), Value, Value);
		return true;
	}

	bool FScanner::ScanNumber(TCHAR Ch, FToken& OutToken)
	{
		// An int, a float, or - when letters follow - a name that starts with digits.
		FString Value = ChrText(Ch);
		for (;;)
		{
			const TCHAR C = Get();
			if (C == 0)
			{
				break;
			}
			if (IsDigit(C))
			{
				Value += C;
			}
			else if (!IsMinusSign(C) && IsStringChar(C))
			{
				// "workaround that allows names to begin with digits"
				return ScanName(C, Value, false, OutToken);
			}
			else if (C == TEXT('.'))
			{
				return ScanFloat(Value, OutToken);
			}
			else
			{
				Putback();
				break;
			}
		}
		OutToken = MakeToken(TEXT("int"), FString::Printf(TEXT("%lld"), FCString::Atoi64(*Value)));
		OutToken.IntValue = FCString::Atoi64(*Value);
		return true;
	}

	bool FScanner::ScanFloat(const FString& IntPart, FToken& OutToken)
	{
		FString Value = IntPart + TEXT(".");
		for (;;)
		{
			const TCHAR C = Get();
			if (C == 0)
			{
				break;
			}
			if (IsDigit(C))
			{
				Value += C;
			}
			else if (IsAlpha(C) || C == TEXT('_'))
			{
				Fail(TEXT("syntax_error"), LineNumber, Value + ChrText(C));
				return false;
			}
			else
			{
				Putback();
				break;
			}
		}
		if (Value == TEXT("."))
		{
			Fail(TEXT("syntax_error"), LineNumber, Value);
			return false;
		}
		const double Number = FCString::Atod(*Value);
		OutToken = MakeToken(TEXT("float"), FormatFloat(Number));
		OutToken.NumberValue = Number;
		return true;
	}

	bool FScanner::ScanSpecial(TCHAR Ch, FToken& OutToken)
	{
		const bool bWasExpectName = bExpectName;
		bExpectName = false;
		switch (Ch)
		{
		case TEXT('\n'):
			OutToken = MakeToken(TEXT("newline"), TEXT("newline"), TEXT("<newline>"));
			return true;
		case TEXT('('):
			OutToken = MakeToken(TEXT("special"), TEXT("open"), TEXT("("));
			return true;
		case TEXT('['):
			OutToken = MakeToken(TEXT("special"), TEXT("open"), TEXT("["));
			return true;
		case TEXT(')'):
			OutToken = MakeToken(TEXT("special"), TEXT("close"), TEXT(")"));
			return true;
		case TEXT(']'):
			OutToken = MakeToken(TEXT("special"), TEXT("close"), TEXT("]"));
			return true;
		case TEXT('+'):
			OutToken = MakeToken(TEXT("special"), TEXT("plus"), TEXT("+"));
			return true;
		case TEXT('*'):
			OutToken = MakeToken(TEXT("special"), TEXT("mult"), TEXT("*"));
			return true;
		case TEXT('/'):
			OutToken = MakeToken(TEXT("special"), TEXT("div"), TEXT("/"));
			return true;
		case 0:
			Fail(TEXT("syntax_error"), LineNumber, TEXT(""));
			return false;
		default:
			break;
		}
		if (Ch == TEXT('.'))
		{
			if (IsDigit(Peek()))
			{
				return ScanFloat(FString(), OutToken);
			}
			return TolerantOr(bWasExpectName, Ch, TEXT("member"), OutToken);
		}
		if (IsMinusSign(Ch))
		{
			if (Peek() == '>')
			{
				Get();
				OutToken = MakeToken(TEXT("special"), TEXT("ref"), TEXT("->"));
				return true;
			}
			return TolerantOr(bWasExpectName, Ch, TEXT("minus"), OutToken);
		}
		if (Ch == TEXT('='))
		{
			const TCHAR Nxt = Peek();
			if (Nxt == 0)
			{
				Fail(TEXT("syntax_error"), LineNumber, TEXT("="));
				return false;
			}
			if (Nxt == '=')
			{
				Get();
				OutToken = MakeToken(TEXT("special"), TEXT("cmp_eq"), TEXT("=="));
				return true;
			}
			if (Nxt == ' ')
			{
				Get();
				if (Peek() == 0)
				{
					OutToken = MakeToken(TEXT("special"), TEXT("cmp_eq"), TEXT("="));
				}
				else
				{
					OutToken = MakeToken(TEXT("special"), TEXT("cmp_eq"), TEXT("= "));
				}
				return true;
			}
			if (Nxt == TEXT('<') || Nxt == TEXT('>'))
			{
				Get();
				const FString Pair = FString::Printf(TEXT("%c%c"), Ch, Nxt);
				Warn(TEXT("invalid_operator"), LineNumber, Pair);
				OutToken = MakeToken(TEXT("special"), TEXT("cmp_eq"), Pair);
				return true;
			}
			OutToken = MakeToken(TEXT("special"), TEXT("cmp_eq"), TEXT("="));
			return true;
		}
		if (Ch == TEXT('!'))
		{
			TCHAR Nxt = Peek();
			if (Nxt == ' ')
			{
				Get();
				Nxt = Peek();
			}
			if (Nxt != '=')
			{
				Fail(TEXT("syntax_error"), LineNumber, TEXT("!"));
				return false;
			}
			Get();
			OutToken = MakeToken(TEXT("special"), TEXT("cmp_ne"), TEXT("!="));
			return true;
		}
		if (Ch == TEXT('<') || Ch == '>')
		{
			return ScanCompare(Ch, Ch == '<', OutToken);
		}
		Fail(TEXT("syntax_error"), LineNumber, ChrText(Ch));
		return false;
	}

	bool FScanner::ScanCompare(TCHAR Ch, bool bLess, FToken& OutToken)
	{
		const TCHAR* const LtValue = bLess ? TEXT("cmp_lt") : TEXT("cmp_gt");
		const TCHAR* const LeValue = bLess ? TEXT("cmp_le") : TEXT("cmp_ge");
		const TCHAR* const LtLt = bLess ? TEXT("<") : TEXT(">");
		const TCHAR* const LeGe = bLess ? TEXT("<=") : TEXT(">=");
		TCHAR Nxt = Peek();
		if (Nxt == '=')
		{
			Get();
			if (Peek() == '=')
			{
				Get();
			}
			OutToken = MakeToken(TEXT("special"), LeValue, LeGe);
			return true;
		}
		if (Nxt == ' ')
		{
			Get();
			const FString Lit = FString::Printf(TEXT("%c "), Ch);
			OutToken = MakeToken(TEXT("special"), LtValue, Lit);
			return true;
		}
		if (Nxt == TEXT('<') || Nxt == TEXT('>'))
		{
			Get();
			const FString Pair = FString::Printf(TEXT("%c%c"), Ch, Nxt);
			Warn(TEXT("invalid_operator"), LineNumber, Pair);
			OutToken = MakeToken(TEXT("special"), LtValue, Pair);
			return true;
		}
		OutToken = MakeToken(TEXT("special"), LtValue, LtLt);
		return true;
	}

	bool FScanner::TolerantOr(bool bWasExpectName, TCHAR Ch, const TCHAR* Value, FToken& OutToken)
	{
		if (bWasExpectName)
		{
			return ScanName(Ch, FString(), true, OutToken);
		}
		OutToken = MakeToken(TEXT("special"), Value, ChrText(Ch));
		return true;
	}

	// --------------------------------------------------------------------------- the dump

	namespace
	{
		void DumpNode(TArray<FString>& Out, const TSharedPtr<const FNode>& Node, int32 Depth, const FString& Label);

		void DumpList(TArray<FString>& Out, const TArray<TSharedPtr<FNode>>& Nodes, int32 Depth, const FString& Label)
		{
			for (const TSharedPtr<FNode>& Node : Nodes)
			{
				DumpNode(Out, Node, Depth, Label);
			}
		}

		// One line of the dump: the label of the field the node came from, its kind, and its fields.
		void DumpLine(TArray<FString>& Out, int32 Depth, const FString& Label, const FString& Kind,
					  const TArray<FString>& Fields)
		{
			FString Line;
			for (int32 Space = 0; Space < Depth; ++Space)
			{
				Line += TEXT("  ");
			}
			if (!Label.IsEmpty() && Label != Kind)
			{
				Line += Label + TEXT(" ");
			}
			Line += Kind;
			for (const FString& FieldText : Fields)
			{
				Line += TEXT(" ") + FieldText;
			}
			Out.Add(Line);
		}

		FString Field(const TCHAR* Name, const FString& Value)
		{
			return FString(Name) + TEXT("=") + FormatField(Value);
		}

		FString Field(const TCHAR* Name, double Value) { return FString(Name) + TEXT("=") + FormatFloat(Value); }

		FString Field(const TCHAR* Name, int64 Value)
		{
			return FString(Name) + TEXT("=") + FString::Printf(TEXT("%lld"), Value);
		}

		FString Field(const TCHAR* Name, bool Value) { return FString(Name) + TEXT("=") + (Value ? TEXT("1") : TEXT("0")); }

		void DumpNode(TArray<FString>& Out, const TSharedPtr<const FNode>& Node, int32 Depth, const FString& Label)
		{
			if (!Node.IsValid())
			{
				return;
			}
			const FString& Kind = Node->Kind;
			TArray<FString> Fields;
			TArray<TPair<FString, TSharedPtr<const FNode>>> Children;
			TArray<TPair<FString, const TArray<TSharedPtr<FNode>>*>> Lists;

			if (Kind == TEXT("return"))
			{
			}
			else if (Kind == TEXT("declare"))
			{
				Fields.Add(Field(TEXT("type"), Node->Type));
				Fields.Add(Field(TEXT("name"), Node->Name));
			}
			else if (Kind == TEXT("set"))
			{
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("target"), Node->Target));
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("value"), Node->Value));
			}
			else if (Kind == TEXT("while"))
			{
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("test"), Node->Test));
				Lists.Add(TPair<FString, const TArray<TSharedPtr<FNode>>*>(TEXT("body"), &Node->Body));
			}
			else if (Kind == TEXT("messagebox"))
			{
				Fields.Add(Field(TEXT("message"), Node->Message));
				for (const FString& Button : Node->Buttons)
				{
					Fields.Add(Field(TEXT("button"), Button));
				}
			}
			else if (Kind == TEXT("instruction"))
			{
				Fields.Add(Field(TEXT("name"), Node->Name));
				Fields.Add(Field(TEXT("explicit"), Node->Id));
				Lists.Add(TPair<FString, const TArray<TSharedPtr<FNode>>*>(TEXT("arg"), &Node->Args));
			}
			else if (Kind == TEXT("call"))
			{
				Fields.Add(Field(TEXT("name"), Node->Name));
				Fields.Add(Field(TEXT("explicit"), Node->Id));
				Fields.Add(Field(TEXT("return"), Node->Type));
				Lists.Add(TPair<FString, const TArray<TSharedPtr<FNode>>*>(TEXT("arg"), &Node->Args));
			}
			else if (Kind == TEXT("expr"))
			{
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("expr"), Node->Expr));
			}
			else if (Kind == TEXT("int"))
			{
				Fields.Add(Field(TEXT("value"), Node->IntValue));
			}
			else if (Kind == TEXT("float"))
			{
				Fields.Add(Field(TEXT("value"), Node->NumberValue));
			}
			else if (Kind == TEXT("string") || Kind == TEXT("id") || Kind == TEXT("discarded"))
			{
				Fields.Add(Field(TEXT("value"), Node->Text));
			}
			else if (Kind == TEXT("group"))
			{
				Fields.Add(Field(TEXT("explicit"), Node->Id));
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("expr"), Node->Expr));
			}
			else if (Kind == TEXT("variable"))
			{
				Fields.Add(Field(TEXT("name"), Node->Name));
			}
			else if (Kind == TEXT("member"))
			{
				Fields.Add(Field(TEXT("id"), Node->Id));
				Fields.Add(Field(TEXT("member"), Node->Member));
			}
			else if (Kind == TEXT("binary"))
			{
				Fields.Add(Field(TEXT("op"), Node->Name));
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("left"), Node->Left));
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("right"), Node->Right));
			}
			else if (Kind == TEXT("neg"))
			{
				Children.Add(TPair<FString, TSharedPtr<const FNode>>(TEXT("expr"), Node->Expr));
			}
			// The line comes last, as it does in the dict of the Python node. The string, id and discarded
			// arguments of OpenMW have none.
			if (Node->bHasLine)
			{
				Fields.Add(Field(TEXT("line"), static_cast<int64>(Node->Line)));
			}
			DumpLine(Out, Depth, Label, Kind, Fields);
			if (Kind == TEXT("if"))
			{
				// One "clause" line per branch of the if - the if and every elseif - and then the else.
				for (const FClause& Clause : Node->Clauses)
				{
					TArray<FString> ClauseFields;
					ClauseFields.Add(Field(TEXT("implied"), Clause.bImplied));
					DumpLine(Out, Depth + 1, Label, TEXT("clause"), ClauseFields);
					DumpNode(Out, Clause.Test, Depth + 2, TEXT("test"));
					DumpList(Out, Clause.Body, Depth + 2, TEXT("body"));
				}
				if (Node->Else.IsValid())
				{
					DumpList(Out, *Node->Else, Depth + 1, TEXT("else"));
				}
				return;
			}
			for (const TPair<FString, TSharedPtr<const FNode>>& Child : Children)
			{
				DumpNode(Out, Child.Value, Depth + 1, Child.Key);
			}
			for (const TPair<FString, const TArray<TSharedPtr<FNode>>*>& List : Lists)
			{
				DumpList(Out, *List.Value, Depth + 1, List.Key);
			}
		}
	}

	FString DumpTree(const TArray<TSharedPtr<FNode>>& Body)
	{
		TArray<FString> Lines;
		for (const TSharedPtr<FNode>& Node : Body)
		{
			DumpNode(Lines, Node, 0, FString());
		}
		return FString::Join(Lines, TEXT("\n"));
	}

	FString DumpTree(const FParseResult& Result)
	{
		return DumpTree(Result.Body);
	}
}

// --------------------------------------------------------------------------- the parser

namespace MwScript
{
	namespace
	{
		// A node with its kind and the line of the token it started on.
		TSharedPtr<FNode> MakeNode(const TCHAR* Kind, int32 Line)
		{
			TSharedPtr<FNode> Out = MakeShared<FNode>();
			Out->Kind = Kind;
			Out->Line = Line;
			Out->bHasLine = true;
			return Out;
		}

		// A node for one argument of an instruction or a function: StringParser and DiscardParser keep no
		// line of their own, which is what the dump shows as a field list without "line".
		TSharedPtr<FNode> MakeArgNode(const TCHAR* Kind, const FString& Value)
		{
			TSharedPtr<FNode> Out = MakeShared<FNode>();
			Out->Kind = Kind;
			Out->Text = Value;
			return Out;
		}
	}

	/* The statements and the expressions of one script, as a tree: FileParser, LineParser,
	   DeclarationParser, ControlParser, ExprParser and the argument parsers of components/compiler, which
	   is what mwscript.py's Parser is.

	   The Python raises the errors of parser.cpp and Parser.parse catches them. There are no C++ exceptions
	   here: an error sets bAborted and the pending notice, and every function returns what it has as the
	   exception would unwind. */
	class FParser
	{
	public:
		FParser(const FContext& InContext, const TMap<FString, TCHAR>* InLocals)
			: Context(InContext)
		{
			if (InLocals != nullptr)
			{
				// Parser.__init__: the locals of the script of the actor, which DialogueManager::compile
				// hands to the parser of a result script.
				for (const TPair<FString, TCHAR>& Pair : *InLocals)
				{
					const TCHAR Type = Pair.Value == TEXT('l') || Pair.Value == TEXT('f') ? Pair.Value : TEXT('s');
					Locals.Add(Pair.Key.ToLower(), Type);
					LocalOrder.Add(Pair.Key.ToLower());
				}
			}
		}

		FParseResult Run(const FString& Text, const FString& Name, bool bEnd);

	private:
		struct FBlockResult
		{
			TArray<TSharedPtr<FNode>> Statements;
			// The keyword that stopped the block, when one did.
			bool bStopped = false;
			FToken Stop;
		};

		// -- the tokens
		bool Peek(FToken& OutToken);
		bool Next(FToken& OutToken);
		bool SkipNewlines(FToken& OutToken);
		void SkipLine();
		void Warn(const TCHAR* Cause, int32 Line, const FString& Text = FString());
		void Raise(const TCHAR* Cause, int32 Line, const FString& Text = FString());
		void AddLocal(const FString& Name, TCHAR Type);

		// -- the script
		void Script(bool bEnd);
		FBlockResult Block(const TArray<FString>& Stop, bool bEnd, bool bTop);

		// -- the statements
		TSharedPtr<FNode> Statement(const FToken& Tok, bool bTop);
		TSharedPtr<FNode> Declaration(const FToken& Tok);
		TSharedPtr<FNode> Set(const FToken& Tok);
		TSharedPtr<FNode> If(const FToken& Tok, bool bImplied);
		TSharedPtr<FNode> While(const FToken& Tok);
		TSharedPtr<FNode> MessageBox(const FToken& Tok);
		void RestOfLineOk();
		void EndOfLine();

		// -- instructions, functions and explicit references
		TSharedPtr<FNode> CallOrExpression(const FToken& Tok);
		TSharedPtr<FNode> Instruction(const FToken& Tok, const FExtension& Extension);
		TSharedPtr<FNode> Explicit(const FToken& Tok);

		// -- the arguments of a function or an instruction
		TArray<TSharedPtr<FNode>> Arguments(const FString& ArgTypes, const FToken& Tok);
		bool StringArgument(const FToken& Tok, TCHAR Ch, bool bOptional, FString& OutValue);
		bool DiscardArgument(FString& OutValue);
		void JunkArgument();
		bool OptionalExpressionArgument(TSharedPtr<FNode>& OutNode);

		// -- the expressions
		TSharedPtr<FNode> ExpressionStatement(const FToken& First);
		TSharedPtr<FNode> Expression(const FToken* First, bool bInArguments);
		TSharedPtr<FNode> Binary(const FToken* First, int32 Prec, bool bInArguments);
		TSharedPtr<FNode> OpLoop(const TSharedPtr<FNode>& Left, int32 Prec, bool bInArguments);
		TSharedPtr<FNode> Unary(const FToken* Tok, bool bInArguments);
		TSharedPtr<FNode> Primary(const FToken& Tok, bool bInArguments);
		TSharedPtr<FNode> ExplicitAfterArrow(const FToken& Tok, const FString& RefId);
		TSharedPtr<FNode> ExpressionTail(const TSharedPtr<FNode>& Node, bool bInArguments, int32 Prec);

		FContext Context;
		TSharedPtr<FScanner> Scanner;
		// The locals of the script: the ones it was given and the ones it declares, in that order.
		TMap<FString, TCHAR> Locals;
		TArray<FString> LocalOrder;
		FParseResult Result;
		// The error Python would have raised, and whether it was.
		bool bAborted = false;
		FNotice Pending;
	};
}

namespace MwScript
{
	FParseResult FParser::Run(const FString& Text, const FString& Name, bool bEnd)
	{
		Scanner = MakeShared<FScanner>(Text);
		Result = FParseResult();
		Result.Name = Name;
		Script(bEnd);
		if (bAborted)
		{
			Result.Errors.Add(Pending);
		}
		Result.Locals = LocalOrder;
		// Parser.parse: the warnings of the scanner come first.
		TArray<FNotice> All = Scanner->Warnings;
		All.Append(Result.Warnings);
		Result.Warnings = MoveTemp(All);
		return Result;
	}

	bool FParser::Peek(FToken& OutToken)
	{
		if (bAborted)
		{
			return false;
		}
		if (!Scanner->Next(OutToken))
		{
			if (Scanner->bError)
			{
				bAborted = true;
				Pending = Scanner->Error;
			}
			return false;
		}
		Scanner->Unget(OutToken);
		return true;
	}

	bool FParser::Next(FToken& OutToken)
	{
		if (bAborted)
		{
			return false;
		}
		if (!Scanner->Next(OutToken))
		{
			if (Scanner->bError)
			{
				bAborted = true;
				Pending = Scanner->Error;
			}
			return false;
		}
		return true;
	}

	// The next token that is not a newline; false at the end of the script.
	bool FParser::SkipNewlines(FToken& OutToken)
	{
		for (;;)
		{
			FToken Token;
			if (!Next(Token))
			{
				return false;
			}
			if (!Token.IsNewline())
			{
				OutToken = Token;
				return true;
			}
		}
	}

	// Skip to the end of the line, the way SkipParser does.
	void FParser::SkipLine()
	{
		for (;;)
		{
			FToken Token;
			if (!Next(Token) || Token.IsNewline())
			{
				return;
			}
		}
	}

	void FParser::Warn(const TCHAR* Cause, int32 Line, const FString& Text)
	{
		FNotice Notice;
		Notice.Cause = Cause;
		Notice.Line = Line;
		Notice.Text = Text;
		Result.Warnings.Add(Notice);
	}

	void FParser::Raise(const TCHAR* Cause, int32 Line, const FString& Text)
	{
		if (!bAborted)
		{
			bAborted = true;
			Pending.Cause = Cause;
			Pending.Line = Line;
			Pending.Text = Text;
		}
	}

	void FParser::AddLocal(const FString& Name, TCHAR Type)
	{
		const FString Key = Name.ToLower();
		if (!Locals.Contains(Key))
		{
			LocalOrder.Add(Key);
		}
		Locals.Add(Key, Type);
	}

	/* FileParser: the begin line, the body, the end line; after the end line nothing is read. The name of
	   the script is read with tolerant names and may be a keyword - "begin BILL_TT_Bulfim_gra-Shugharz" and
	   "Begin Pub_RavenRock" both come out of the ESMs. */
	void FParser::Script(bool bEnd)
	{
		FToken Tok;
		bool bHave = SkipNewlines(Tok);
		if (bAborted)
		{
			return;
		}
		if (bHave && Tok.IsKeyword(TEXT("begin")))
		{
			Scanner->bTolerantNames = true;
			FToken Begin;
			const bool bBegin = Next(Begin);
			Scanner->bTolerantNames = false;
			if (bAborted)
			{
				return;
			}
			if (!bBegin || (Begin.Kind != TEXT("name") && Begin.Kind != TEXT("keyword")))
			{
				Warn(TEXT("stray_special"), Tok.Line, Tok.Literal);
			}
			else
			{
				Result.Name = Begin.Literal.IsEmpty() ? Begin.Value : Begin.Literal;
			}
			// The newline that ends the begin line: one token, as in mwscript.py. Skipping every newline
			// here would eat the first statement of a script whose begin line is followed by a blank one.
			Next(Tok);
			if (bAborted)
			{
				return;
			}
		}
		else if (bHave)
		{
			Scanner->Unget(Tok);
		}
		const FBlockResult BlockResult = Block(TArray<FString>(), false, true);
		Result.Body = BlockResult.Statements;
		if (bAborted)
		{
			return;
		}
		if (BlockResult.bStopped && BlockResult.Stop.IsKeyword(TEXT("end")))
		{
			// "we are done here -> ignore the rest of the script": the end line may hold garbage.
			SkipLine();
		}
	}

	/* The statements of a block, up to one of the stop keywords, the "End" of the script or EOF. */
	FParser::FBlockResult FParser::Block(const TArray<FString>& Stop, bool bEnd, bool bTop)
	{
		FBlockResult Out;
		for (;;)
		{
			FToken Tok;
			const bool bHave = SkipNewlines(Tok);
			if (bAborted)
			{
				return Out;
			}
			if (!bHave)
			{
				if (!bTop && Stop.Num() > 0)
				{
					// ControlParser: the block never met its endif or its endwhile.
					FNotice Notice;
					Notice.Cause = Stop.Contains(TEXT("endif")) ? TEXT("unterminated_if") : TEXT("unterminated_while");
					Notice.Line = Scanner->Line();
					Notice.Text = FString();
					Result.Errors.Add(Notice);
				}
				return Out;
			}
			if (Tok.Kind == TEXT("keyword"))
			{
				if (Stop.Contains(Tok.Value))
				{
					Out.bStopped = true;
					Out.Stop = Tok;
					return Out;
				}
				if (Tok.Value == TEXT("end"))
				{
					if (bEnd || bTop)
					{
						Out.bStopped = true;
						Out.Stop = Tok;
						return Out;
					}
					Warn(TEXT("stray_end"), Tok.Line);
					continue;
				}
				if ((Tok.Value == TEXT("endif") || Tok.Value == TEXT("else") || Tok.Value == TEXT("elseif")
					|| Tok.Value == TEXT("endwhile")) && bTop)
				{
					// "stray endif", "stray else": a warning in OpenMW, the line is dropped.
					Warn(*FString::Printf(TEXT("stray_%s"), *Tok.Value), Tok.Line);
					SkipLine();
					continue;
				}
			}
			const TSharedPtr<FNode> Stmt = Statement(Tok, bTop);
			if (bAborted)
			{
				return Out;
			}
			if (Stmt.IsValid())
			{
				Out.Statements.Add(Stmt);
			}
		}
	}

	TSharedPtr<FNode> FParser::Statement(const FToken& Tok, bool bTop)
	{
		if (Tok.Kind == TEXT("keyword"))
		{
			const FString& Keyword = Tok.Value;
			if (Keyword == TEXT("short") || Keyword == TEXT("long") || Keyword == TEXT("float"))
			{
				return Declaration(Tok);
			}
			if (Keyword == TEXT("set"))
			{
				return Set(Tok);
			}
			if (Keyword == TEXT("if"))
			{
				return If(Tok, false);
			}
			if (Keyword == TEXT("while"))
			{
				return While(Tok);
			}
			if (Keyword == TEXT("return"))
			{
				RestOfLineOk();
				return MakeNode(TEXT("return"), Tok.Line);
			}
			if (Keyword == TEXT("messagebox"))
			{
				return MessageBox(Tok);
			}
			if (Keyword == TEXT("endif") || Keyword == TEXT("else") || Keyword == TEXT("elseif")
				|| Keyword == TEXT("endwhile") || Keyword == TEXT("begin") || Keyword == TEXT("end")
				|| Keyword == TEXT("to"))
			{
				Raise(TEXT("unexpected_keyword"), Tok.Line, Tok.Literal);
				return nullptr;
			}
			return CallOrExpression(Tok);
		}
		if (Tok.Kind == TEXT("special") && Tok.Value == TEXT("open"))
		{
			// ScriptParser: a line that starts with '(' is an if without the if.
			return If(Tok, true);
		}
		return CallOrExpression(Tok);
	}

	// DeclarationParser: a type and one name; a keyword or an integer is a name too.
	TSharedPtr<FNode> FParser::Declaration(const FToken& Tok)
	{
		FToken NameTok;
		const bool bHave = Next(NameTok);
		if (bAborted)
		{
			return nullptr;
		}
		if (!bHave || NameTok.IsNewline())
		{
			Raise(TEXT("unexpected_special"), Tok.Line, TEXT("local variable name"));
			return nullptr;
		}
		if (NameTok.Kind == TEXT("keyword"))
		{
			// "allow keywords to be used as local variable names. MW script compiler, you suck!"
			Warn(TEXT("keyword_as_variable_name"), NameTok.Line, NameTok.Literal);
		}
		else if (NameTok.Kind != TEXT("name") && NameTok.Kind != TEXT("int") && NameTok.Kind != TEXT("float"))
		{
			Raise(*FString::Printf(TEXT("unexpected_%s"), *NameTok.Kind), NameTok.Line, NameTok.Literal);
			return nullptr;
		}
		const FString Var = NameTok.Kind == TEXT("name") ? NameTok.Value : NameTok.Literal;
		AddLocal(Var, Tok.Value == TEXT("long") ? TEXT('l') : (Tok.Value == TEXT("float") ? TEXT('f') : TEXT('s')));
		FToken Rest;
		const bool bRest = Next(Rest);
		if (bAborted)
		{
			return nullptr;
		}
		if (bRest && !Rest.IsNewline())
		{
			Warn(TEXT("extra_text_after_declaration"), Rest.Line, Rest.Literal);
			SkipLine();
		}
		TSharedPtr<FNode> Node = MakeNode(TEXT("declare"), Tok.Line);
		Node->Type = Tok.Value;
		Node->Name = Var;
		return Node;
	}

	// LineParser: "set <name> to <expr>", or "set <id>.<member> to <expr>".
	TSharedPtr<FNode> FParser::Set(const FToken& Tok)
	{
		FToken NameTok;
		const bool bHave = Next(NameTok);
		if (bAborted)
		{
			return nullptr;
		}
		if (!bHave || NameTok.IsNewline())
		{
			Raise(TEXT("unexpected_special"), Tok.Line, TEXT("set"));
			return nullptr;
		}
		if (NameTok.Kind == TEXT("keyword") && NameTok.Value != TEXT("to"))
		{
			// "allow keywords to be used as variable names when assigning a value to a variable"
			Warn(TEXT("keyword_as_variable_name"), NameTok.Line, NameTok.Literal);
		}
		if (NameTok.Kind != TEXT("name") && NameTok.Kind != TEXT("keyword") && NameTok.Kind != TEXT("int")
			&& NameTok.Kind != TEXT("float"))
		{
			Raise(*FString::Printf(TEXT("unexpected_%s"), *NameTok.Kind), NameTok.Line, NameTok.Literal);
			return nullptr;
		}
		TSharedPtr<FNode> Target = MakeShared<FNode>();
		Target->Kind = TEXT("variable");
		Target->Name = NameTok.Kind == TEXT("name") ? NameTok.Value : NameTok.Literal;
		if (Context.bIdsKnown && !Locals.Contains(Target->Name.ToLower()) && !Context.IsGlobal(Target->Name)
			&& !Context.IsId(Target->Name))
		{
			// LineParser: "Unknown variable", and the line is skipped.
			Warn(TEXT("unknown_variable"), NameTok.Line, Target->Name);
		}

		FToken Look;
		const bool bLook = Peek(Look);
		if (bAborted)
		{
			return nullptr;
		}
		if (bLook && Look.IsSpecial(TEXT("member")))
		{
			Next(Look);
			FToken Member;
			const bool bMember = Next(Member);
			if (bAborted)
			{
				return nullptr;
			}
			if (!bMember || (Member.Kind != TEXT("name") && Member.Kind != TEXT("keyword")))
			{
				Raise(*FString::Printf(TEXT("unexpected_%s"), bMember ? *Member.Kind : TEXT("end_of_file")),
					  Tok.Line, TEXT("member"));
				return nullptr;
			}
			const FString Id = Target->Name;
			Target = MakeNode(TEXT("member"), Tok.Line);
			Target->Id = Id;
			Target->Member = Member.Value;
		}
		else if (bLook && Look.IsSpecial(TEXT("ref")))
		{
			// "Stray explicit reference" in the middle of a set.
			Next(Look);
			Warn(TEXT("stray_explicit_reference"), Look.Line);
			return Set(Tok);
		}

		FToken ToTok;
		const bool bTo = Next(ToTok);
		if (bAborted)
		{
			return nullptr;
		}
		if (!bTo || !ToTok.IsKeyword(TEXT("to")))
		{
			Raise(bTo ? TEXT("missing_to") : TEXT("end_of_file"), Tok.Line, bTo ? ToTok.Literal : FString());
			return nullptr;
		}
		FToken ValueTok;
		const bool bValue = Next(ValueTok);
		if (bAborted)
		{
			return nullptr;
		}
		const TSharedPtr<FNode> Value = Expression(bValue ? &ValueTok : nullptr, false);
		if (bAborted)
		{
			return nullptr;
		}
		EndOfLine();
		if (bAborted)
		{
			return nullptr;
		}
		TSharedPtr<FNode> Node = MakeNode(TEXT("set"), Tok.Line);
		Node->Target = Target;
		Node->Value = Value;
		return Node;
	}

	// ControlParser: if, the elseif chain, the else, the endif.
	TSharedPtr<FNode> FParser::If(const FToken& Tok, bool bImplied)
	{
		TSharedPtr<FNode> Node = MakeNode(TEXT("if"), Tok.Line);
		FToken TestTok;
		const bool bTest = Next(TestTok);
		if (bAborted)
		{
			return nullptr;
		}
		FClause Clause;
		Clause.Test = Expression(bTest ? &TestTok : nullptr, false);
		if (bAborted)
		{
			return nullptr;
		}
		const TArray<FString> Stop = { TEXT("endif"), TEXT("elseif"), TEXT("else") };
		FBlockResult Body = Block(Stop, false, false);
		if (bAborted)
		{
			return nullptr;
		}
		Clause.Body = Body.Statements;
		Clause.bImplied = bImplied;
		Node->Clauses.Add(MoveTemp(Clause));

		while (Body.bStopped && Body.Stop.Value == TEXT("elseif"))
		{
			FToken NextTest;
			const bool bNextTest = Next(NextTest);
			if (bAborted)
			{
				return nullptr;
			}
			FClause ElseIf;
			ElseIf.Test = Expression(bNextTest ? &NextTest : nullptr, false);
			if (bAborted)
			{
				return nullptr;
			}
			Body = Block(Stop, false, false);
			if (bAborted)
			{
				return nullptr;
			}
			ElseIf.Body = Body.Statements;
			Node->Clauses.Add(MoveTemp(ElseIf));
		}

		if (Body.bStopped && Body.Stop.Value == TEXT("else"))
		{
			FToken Junk;
			const bool bJunk = Peek(Junk);
			if (bAborted)
			{
				return nullptr;
			}
			if (bJunk && !Junk.IsNewline())
			{
				Warn(TEXT("extra_text_after_else"), Junk.Line, Junk.Literal);
				SkipLine();
			}
			Body = Block(TArray<FString>({ TEXT("endif") }), false, false);
			if (bAborted)
			{
				return nullptr;
			}
			Node->Else = MakeShared<TArray<TSharedPtr<FNode>>>(Body.Statements);
		}
		if (!Body.bStopped || Body.Stop.Value != TEXT("endif"))
		{
			Raise(TEXT("unterminated_if"), Tok.Line, Tok.Literal);
			return nullptr;
		}
		return Node;
	}

	TSharedPtr<FNode> FParser::While(const FToken& Tok)
	{
		FToken TestTok;
		const bool bTest = Next(TestTok);
		if (bAborted)
		{
			return nullptr;
		}
		const TSharedPtr<FNode> Test = Expression(bTest ? &TestTok : nullptr, false);
		if (bAborted)
		{
			return nullptr;
		}
		const FBlockResult Body = Block(TArray<FString>({ TEXT("endwhile") }), false, false);
		if (bAborted)
		{
			return nullptr;
		}
		if (!Body.bStopped)
		{
			Raise(TEXT("unterminated_while"), Tok.Line, Tok.Literal);
			return nullptr;
		}
		TSharedPtr<FNode> Node = MakeNode(TEXT("while"), Tok.Line);
		Node->Test = Test;
		Node->Body = Body.Statements;
		return Node;
	}

	/* LineParser: "messagebox <name> <button>..." - the strict keywords make the buttons names, and after
	   the keyword a quoted string may run over a newline. */
	TSharedPtr<FNode> FParser::MessageBox(const FToken& Tok)
	{
		Scanner->bStrictKeywords = true;
		FToken Message;
		const bool bMessage = Next(Message);
		if (bAborted)
		{
			Scanner->bStrictKeywords = false;
			return nullptr;
		}
		if (!bMessage || (Message.Kind != TEXT("name") && Message.Kind != TEXT("keyword")
			&& Message.Kind != TEXT("string")))
		{
			Raise(*FString::Printf(TEXT("unexpected_%s"), bMessage ? *Message.Kind : TEXT("end_of_file")),
				  Tok.Line, TEXT("messagebox"));
			Scanner->bStrictKeywords = false;
			return nullptr;
		}
		TSharedPtr<FNode> Node = MakeNode(TEXT("messagebox"), Tok.Line);
		Node->Message = Message.Value;
		for (;;)
		{
			FToken Button;
			const bool bButton = Next(Button);
			if (bAborted)
			{
				Scanner->bStrictKeywords = false;
				return nullptr;
			}
			if (!bButton || Button.IsNewline())
			{
				break;
			}
			if (Button.Kind != TEXT("name") && Button.Kind != TEXT("keyword"))
			{
				Raise(*FString::Printf(TEXT("unexpected_%s"), *Button.Kind), Button.Line, Button.Literal);
				Scanner->bStrictKeywords = false;
				return nullptr;
			}
			Node->Buttons.Add(Button.Value);
		}
		Scanner->bStrictKeywords = false;
		return Node;
	}

	void FParser::RestOfLineOk()
	{
		FToken Look;
		const bool bLook = Peek(Look);
		if (bLook && !Look.IsNewline())
		{
			Warn(TEXT("extra_text_after_return"), Look.Line, Look.Literal);
			SkipLine();
		}
	}

	void FParser::EndOfLine()
	{
		FToken Token;
		if (!Next(Token))
		{
			return;
		}
		if (!Token.IsNewline())
		{
			Warn(TEXT("extra_text_after_statement"), Token.Line, Token.Literal);
			SkipLine();
		}
	}
}

namespace MwScript
{
	// A line that is not a keyword statement: an instruction, a function, an "id->", an expression.
	TSharedPtr<FNode> FParser::CallOrExpression(const FToken& Tok)
	{
		if (Tok.Kind == TEXT("keyword"))
		{
			const FExtension* Extension = FindExtension(Tok.Value);
			if (Extension != nullptr)
			{
				if (FCString::Strcmp(Extension->Kind, TEXT("i")) == 0)
				{
					// An instruction is a statement of its own.
					return Instruction(Tok, *Extension);
				}
				return ExpressionStatement(Tok);
			}
		}
		if (Tok.Kind == TEXT("name"))
		{
			FToken Look;
			const bool bLook = Peek(Look);
			if (bAborted)
			{
				return nullptr;
			}
			if (bLook && (Look.IsSpecial(TEXT("ref")) || Look.IsSpecial(TEXT("member"))))
			{
				return Explicit(Tok);
			}
			const FString Lower = Tok.Value.ToLower();
			if (Context.bIdsKnown && !Context.Ids.Contains(Lower) && !Locals.Contains(Lower)
				&& !Context.IsGlobal(Tok.Value))
			{
				// LineParser hands an unknown name to Parser::parseName: "Unexpected name".
				Raise(TEXT("unexpected_name"), Tok.Line, Tok.Literal);
				return nullptr;
			}
		}
		return ExpressionStatement(Tok);
	}

	TSharedPtr<FNode> FParser::Instruction(const FToken& Tok, const FExtension& Extension)
	{
		TArray<TSharedPtr<FNode>> Args = Arguments(Extension.Args, Tok);
		if (bAborted)
		{
			return nullptr;
		}
		EndOfLine();
		if (bAborted)
		{
			return nullptr;
		}
		Result.Functions.Add(Tok.Value);
		TSharedPtr<FNode> Node = MakeNode(TEXT("instruction"), Tok.Line);
		Node->Name = Tok.Value;
		Node->Args = MoveTemp(Args);
		return Node;
	}

	// An explicit reference: "id->Func args", "id.Member", or "id.Member" as an expression line.
	TSharedPtr<FNode> FParser::Explicit(const FToken& Tok)
	{
		const FString RefId = Tok.Value;
		FToken Arrow;
		if (!Next(Arrow))
		{
			if (bAborted)
			{
				return nullptr;
			}
			// Python reads arrow.is_special() without a check: the arrow is there, the caller looked at it.
			Raise(TEXT("end_of_file"), Tok.Line, FString());
			return nullptr;
		}
		if (Arrow.IsSpecial(TEXT("ref")))
		{
			FToken Look;
			const bool bLook = Peek(Look);
			if (bAborted)
			{
				return nullptr;
			}
			if (bLook && Look.IsSpecial(TEXT("open")))
			{
				const TSharedPtr<FNode> Expr = ExplicitAfterArrow(Tok, RefId);
				if (bAborted)
				{
					return nullptr;
				}
				EndOfLine();
				if (bAborted)
				{
					return nullptr;
				}
				TSharedPtr<FNode> Node = MakeNode(TEXT("expr"), Tok.Line);
				Node->Expr = Expr;
				return Node;
			}
			FToken NameTok;
			const bool bName = Next(NameTok);
			if (bAborted)
			{
				return nullptr;
			}
			const FExtension* Extension = (bName && NameTok.Kind == TEXT("keyword"))
				? FindExtension(NameTok.Value) : nullptr;
			if (Extension == nullptr)
			{
				Raise(TEXT("unknown_explicit_function"), Tok.Line, bName ? NameTok.Value : FString());
				return nullptr;
			}
			TArray<TSharedPtr<FNode>> Args = Arguments(Extension->Args, NameTok);
			if (bAborted)
			{
				return nullptr;
			}
			EndOfLine();
			if (bAborted)
			{
				return nullptr;
			}
			Result.Functions.Add(NameTok.Value);
			const bool bInstruction = FCString::Strcmp(Extension->Kind, TEXT("i")) == 0;
			TSharedPtr<FNode> Node = MakeNode(bInstruction ? TEXT("instruction") : TEXT("call"), Tok.Line);
			Node->Name = NameTok.Value;
			Node->Id = RefId;
			Node->Args = MoveTemp(Args);
			return Node;
		}

		// Member access as a statement: "id.Member" alone is an expression line.
		FToken Member;
		const bool bMember = Next(Member);
		if (bAborted)
		{
			return nullptr;
		}
		if (!bMember || (Member.Kind != TEXT("name") && Member.Kind != TEXT("keyword")))
		{
			Raise(*FString::Printf(TEXT("unexpected_%s"), bMember ? *Member.Kind : TEXT("end_of_file")),
				  Tok.Line, TEXT("member"));
			return nullptr;
		}
		TSharedPtr<FNode> Expr = MakeNode(TEXT("member"), Tok.Line);
		Expr->Id = RefId;
		Expr->Member = Member.Value;
		Expr = ExpressionTail(Expr, false, 0);
		if (bAborted)
		{
			return nullptr;
		}
		EndOfLine();
		if (bAborted)
		{
			return nullptr;
		}
		TSharedPtr<FNode> Node = MakeNode(TEXT("expr"), Tok.Line);
		Node->Expr = Expr;
		return Node;
	}

	/* ExprParser::parseArguments: one value per character of the argument string, no commas, and '/'
	   starts the arguments that may be left out. */
	TArray<TSharedPtr<FNode>> FParser::Arguments(const FString& ArgTypes, const FToken& Tok)
	{
		TArray<TSharedPtr<FNode>> Args;
		bool bOptional = false;
		for (int32 Index = 0; Index < ArgTypes.Len(); ++Index)
		{
			// One Scanner::scan call per argument, and its tail clears the expect-name mode the previous
			// argument switched on (scanner.cpp:590-594). Only the messagebox line passes expectNames=true
			// (lineparser.cpp:147), so an expression argument never re-enables it either.
			Scanner->EndArgument();
			const TCHAR Ch = ArgTypes[Index];
			if (Ch == TEXT('/'))
			{
				bOptional = true;
				continue;
			}
			if (Ch == TEXT('S') || Ch == TEXT('c') || Ch == TEXT('x'))
			{
				Scanner->EnableExpectName();
				FString Value;
				if (!StringArgument(Tok, Ch, bOptional, Value))
				{
					if (bAborted)
					{
						return Args;
					}
					break;
				}
				Args.Add(MakeArgNode(Ch == TEXT('S') ? TEXT("string") : TEXT("id"), Value));
				continue;
			}
			if (Ch == TEXT('z'))
			{
				FString Value;
				if (!DiscardArgument(Value))
				{
					if (bAborted)
					{
						return Args;
					}
					break;
				}
				Args.Add(MakeArgNode(TEXT("discarded"), Value));
				continue;
			}
			if (Ch == TEXT('j'))
			{
				JunkArgument();
				if (bAborted)
				{
					return Args;
				}
				continue;
			}
			if (Ch == TEXT('X'))
			{
				TSharedPtr<FNode> Value;
				if (!OptionalExpressionArgument(Value))
				{
					if (bAborted)
					{
						return Args;
					}
					break;
				}
				Args.Add(Value);
				continue;
			}
			FToken Look;
			const bool bLook = Peek(Look);
			if (bAborted)
			{
				return Args;
			}
			if (!bLook || Look.IsNewline()
				|| (Look.Kind == TEXT("special") && Look.Value != TEXT("open") && Look.Value != TEXT("minus")
					&& Look.Value != TEXT("plus")))
			{
				if (bOptional)
				{
					break;
				}
				Raise(TEXT("missing_argument"), Tok.Line, FString::Printf(TEXT("%s %s"), *Tok.Value, *ArgTypes));
				return Args;
			}
			Next(Look);
			if (bAborted)
			{
				return Args;
			}
			const TSharedPtr<FNode> Expr = Expression(&Look, true);
			if (bAborted)
			{
				return Args;
			}
			if (!Expr.IsValid())
			{
				if (bOptional)
				{
					break;
				}
				Raise(TEXT("missing_argument"), Tok.Line, FString::Printf(TEXT("%s %s"), *Tok.Value, *ArgTypes));
				return Args;
			}
			Args.Add(Expr);
		}
		// The last argument's scan clears the flag too, before the line parser reads what follows.
		Scanner->EndArgument();
		return Args;
	}

	// StringParser: one name, quoted string, keyword used as a name, or an integer.
	bool FParser::StringArgument(const FToken& Tok, TCHAR Ch, bool bOptional, FString& OutValue)
	{
		FToken Look;
		const bool bLook = Peek(Look);
		if (bAborted)
		{
			return false;
		}
		if (!bLook || Look.IsNewline() || Look.Kind == TEXT("special") || Look.Kind == TEXT("float"))
		{
			if (bOptional || Ch == TEXT('x'))
			{
				return false;
			}
			Raise(TEXT("missing_argument"), Tok.Line,
				  FString::Printf(TEXT("%s: expected a string argument"), *Tok.Value));
			return false;
		}
		Next(Look);
		if (bAborted)
		{
			return false;
		}
		if (Look.Kind == TEXT("int"))
		{
			Warn(TEXT("integer_as_string"), Look.Line, Look.Literal);
		}
		if (Look.Kind == TEXT("keyword"))
		{
			for (const TCHAR* Keyword : CoreKeywords)
			{
				if (Look.Value == Keyword)
				{
					// StringParser: "pretend this is not a keyword".
					OutValue = Look.Literal;
					return true;
				}
			}
		}
		OutValue = Look.Kind == TEXT("int") ? Look.Literal : Look.Value;
		return true;
	}

	// DiscardParser: one name or number, a '-' in front of it allowed.
	bool FParser::DiscardArgument(FString& OutValue)
	{
		FToken Look;
		bool bLook = Peek(Look);
		if (bAborted)
		{
			return false;
		}
		if (!bLook || Look.IsNewline())
		{
			return false;
		}
		if (Look.IsSpecial(TEXT("minus")))
		{
			Next(Look);
			bLook = Peek(Look);
			if (bAborted)
			{
				return false;
			}
			if (!bLook || (Look.Kind != TEXT("int") && Look.Kind != TEXT("float") && Look.Kind != TEXT("name")))
			{
				return false;
			}
		}
		if (Look.Kind != TEXT("name") && Look.Kind != TEXT("int") && Look.Kind != TEXT("float"))
		{
			return false;
		}
		Next(Look);
		if (bAborted)
		{
			return false;
		}
		OutValue = Look.Literal;
		return true;
	}

	// JunkParser: reads nothing unless the junk is really there; the '.' of it is dropped.
	void FParser::JunkArgument()
	{
		FToken Look;
		if (!Peek(Look))
		{
			return;
		}
		if (Look.IsSpecial(TEXT("member")))
		{
			Next(Look);
			Warn(TEXT("ignoring_found_junk"), Look.Line, Look.Literal);
		}
	}

	bool FParser::OptionalExpressionArgument(TSharedPtr<FNode>& OutNode)
	{
		FToken Look;
		const bool bLook = Peek(Look);
		if (bAborted)
		{
			return false;
		}
		if (!bLook || Look.IsNewline())
		{
			return false;
		}
		if (Look.Kind == TEXT("special") && Look.Value != TEXT("open") && Look.Value != TEXT("minus")
			&& Look.Value != TEXT("plus"))
		{
			return false;
		}
		Next(Look);
		if (bAborted)
		{
			return false;
		}
		OutNode = Expression(&Look, true);
		return OutNode.IsValid();
	}

	TSharedPtr<FNode> FParser::ExpressionStatement(const FToken& First)
	{
		const TSharedPtr<FNode> Expr = Expression(&First, false);
		if (bAborted)
		{
			return nullptr;
		}
		if (!Expr.IsValid())
		{
			Raise(TEXT("missing_expression"), First.Line, First.Literal);
			return nullptr;
		}
		EndOfLine();
		if (bAborted)
		{
			return nullptr;
		}
		TSharedPtr<FNode> Node = MakeNode(TEXT("expr"), First.Line);
		Node->Expr = Expr;
		return Node;
	}

	TSharedPtr<FNode> FParser::Expression(const FToken* First, bool bInArguments)
	{
		if (First == nullptr)
		{
			return nullptr;
		}
		if (First->IsNewline())
		{
			Scanner->Unget(*First);
			return nullptr;
		}
		if (First->Kind == TEXT("special") && (First->Value == TEXT("close") || First->Value == TEXT("member")))
		{
			Scanner->Unget(*First);
			return nullptr;
		}
		return Binary(First, 0, bInArguments);
	}

	TSharedPtr<FNode> FParser::Binary(const FToken* First, int32 Prec, bool bInArguments)
	{
		return OpLoop(Unary(First, bInArguments), Prec, bInArguments);
	}

	TSharedPtr<FNode> FParser::OpLoop(const TSharedPtr<FNode>& LeftIn, int32 Prec, bool bInArguments)
	{
		TSharedPtr<FNode> Left = LeftIn;
		for (;;)
		{
			FToken Look;
			if (!Peek(Look) || bAborted)
			{
				return Left;
			}
			if (Look.Kind != TEXT("special"))
			{
				return Left;
			}
			const int32 OpPrec = Precedence(Look.Value);
			if (OpPrec == 0 || OpPrec <= Prec)
			{
				return Left;
			}
			if (bInArguments && !ArgumentContinues(Look.Value))
			{
				/* "expression ends here - Thank you Morrowind for this rotten syntax :(": an argument of an
				   instruction or a function is one expression, and '+', '-' or a comparison starts the next
				   one (exprparser.cpp:540-571 with mArgument true, exprparser.cpp:618). Inside '(' the
				   argument is a normal expression again - isOpen() of exprparser.cpp:73 - which the group of
				   Primary models by clearing bInArguments. */
				return Left;
			}
			Next(Look);
			if (bAborted)
			{
				return Left;
			}
			FToken RightTok;
			const bool bRight = Next(RightTok);
			if (bAborted)
			{
				return Left;
			}
			const TSharedPtr<FNode> Right = Binary(bRight ? &RightTok : nullptr, OpPrec, bInArguments);
			if (bAborted)
			{
				return Left;
			}
			if (!Right.IsValid())
			{
				Raise(TEXT("bad_expression"), Look.Line, Look.Literal);
				return Left;
			}
			TSharedPtr<FNode> Node = MakeNode(TEXT("binary"), Look.Line);
			Node->Name = Look.Value;
			Node->Left = Left;
			Node->Right = Right;
			Left = Node;
		}
	}

	TSharedPtr<FNode> FParser::Unary(const FToken* Tok, bool bInArguments)
	{
		if (Tok == nullptr)
		{
			Raise(TEXT("missing_expression"), Scanner->Line(), FString());
			return nullptr;
		}
		if (Tok->IsNewline())
		{
			Scanner->Unget(*Tok);
			Raise(TEXT("missing_expression"), Tok->Line, FString());
			return nullptr;
		}
		if (Tok->IsSpecial(TEXT("minus")))
		{
			FToken Operand;
			const bool bOperand = Next(Operand);
			if (bAborted)
			{
				return nullptr;
			}
			const TSharedPtr<FNode> Inner = Unary(bOperand ? &Operand : nullptr, bInArguments);
			if (bAborted)
			{
				return nullptr;
			}
			if (!Inner.IsValid())
			{
				Raise(TEXT("bad_expression"), Tok->Line, TEXT("-"));
				return nullptr;
			}
			TSharedPtr<FNode> Node = MakeNode(TEXT("neg"), Tok->Line);
			Node->Expr = Inner;
			return Node;
		}
		if (Tok->IsSpecial(TEXT("plus")))
		{
			FToken NextTok;
			const bool bNext = Next(NextTok);
			if (bAborted)
			{
				return nullptr;
			}
			return Unary(bNext ? &NextTok : nullptr, bInArguments);
		}
		return Primary(*Tok, bInArguments);
	}

	TSharedPtr<FNode> FParser::Primary(const FToken& Tok, bool bInArguments)
	{
		if (Tok.Kind == TEXT("int"))
		{
			TSharedPtr<FNode> Node = MakeNode(TEXT("int"), Tok.Line);
			Node->bIsInt = true;
			Node->IntValue = Tok.IntValue;
			return Node;
		}
		if (Tok.Kind == TEXT("float"))
		{
			TSharedPtr<FNode> Node = MakeNode(TEXT("float"), Tok.Line);
			Node->NumberValue = Tok.NumberValue;
			return Node;
		}
		if (Tok.IsSpecial(TEXT("open")))
		{
			FToken InnerTok;
			const bool bInner = Next(InnerTok);
			if (bAborted)
			{
				return nullptr;
			}
			const TSharedPtr<FNode> Inner = Expression(bInner ? &InnerTok : nullptr, false);
			if (bAborted)
			{
				return nullptr;
			}
			if (!Inner.IsValid())
			{
				Raise(TEXT("bad_expression"), Tok.Line, TEXT("("));
				return nullptr;
			}
			FToken Close;
			const bool bClose = Next(Close);
			if (bAborted)
			{
				return nullptr;
			}
			if (!bClose || !Close.IsSpecial(TEXT("close")))
			{
				Raise(TEXT("unbalanced_paren"), Tok.Line, TEXT("("));
				return nullptr;
			}
			TSharedPtr<FNode> Node = MakeNode(TEXT("group"), Tok.Line);
			Node->Expr = Inner;
			return Node;
		}
		if (Tok.Kind == TEXT("name"))
		{
			FToken Look;
			const bool bLook = Peek(Look);
			if (bAborted)
			{
				return nullptr;
			}
			if (bLook && Look.IsSpecial(TEXT("member")))
			{
				Next(Look);
				FToken Member;
				const bool bMember = Next(Member);
				if (bAborted)
				{
					return nullptr;
				}
				if (!bMember || (Member.Kind != TEXT("name") && Member.Kind != TEXT("keyword")))
				{
					Raise(*FString::Printf(TEXT("unexpected_%s"), bMember ? *Member.Kind : TEXT("end_of_file")),
						  Tok.Line, TEXT("member"));
					return nullptr;
				}
				TSharedPtr<FNode> Node = MakeNode(TEXT("member"), Tok.Line);
				Node->Id = Tok.Value;
				Node->Member = Member.Value;
				return Node;
			}
			if (bLook && Look.IsSpecial(TEXT("ref")))
			{
				Next(Look);
				return ExplicitAfterArrow(Tok, Tok.Value);
			}
			if (bLook && Context.bIdsKnown && Context.Ids.Contains(Tok.Value.ToLower())
				&& (Look.IsSpecial(TEXT("ref")) || Look.IsSpecial(TEXT("member"))))
			{
				Next(Look);
				return ExplicitAfterArrow(Tok, Tok.Value);
			}
			TSharedPtr<FNode> Node = MakeNode(TEXT("variable"), Tok.Line);
			Node->Name = Tok.Value;
			bool bIsInt = false;
			int64 IntValue = 0;
			double NumberValue = 0.0;
			if (NameAsNumber(Tok.Value, bIsInt, IntValue, NumberValue))
			{
				/* A name that is a plain number: the scanner made it a name because a string argument came
				   before it (enableExpectName of exprparser.cpp, still set when the next argument of the
				   instruction is read). OpenMW turns it into a literal without a word; the warning is ours, so
				   a survey can see how often the quirk is used. */
				Warn(TEXT("name_as_number"), Tok.Line, Tok.Literal);
				TSharedPtr<FNode> Number = MakeNode(bIsInt ? TEXT("int") : TEXT("float"), Tok.Line);
				Number->bIsInt = bIsInt;
				Number->IntValue = IntValue;
				Number->NumberValue = NumberValue;
				return Number;
			}
			if (!Locals.Contains(Tok.Value.ToLower()) && !Context.IsGlobal(Tok.Value)
				&& !Context.IsId(Tok.Value))
			{
				// ExprParser: "Parsing a non-variable string as a number" - OpenMW pushes 0.0 for a name that
				// is neither a local, a global nor an id; the tree keeps the name and lets the interpreter
				// decide, but the survey reports the same warning.
				Warn(TEXT("name_as_number"), Tok.Line, Tok.Literal);
			}
			return Node;
		}
		if (Tok.Kind == TEXT("keyword"))
		{
			const FExtension* Extension = FindExtension(Tok.Value);
			if (Extension != nullptr)
			{
				if (FCString::Strcmp(Extension->Kind, TEXT("f")) == 0)
				{
					Result.Functions.Add(Tok.Value);
					TArray<TSharedPtr<FNode>> CallArgs = Arguments(Extension->Args, Tok);
					if (bAborted)
					{
						return nullptr;
					}
					TSharedPtr<FNode> Node = MakeNode(TEXT("call"), Tok.Line);
					Node->Name = Tok.Value;
					Node->Type = Extension->Return;
					Node->Args = MoveTemp(CallArgs);
					return Node;
				}
				// An instruction inside an expression: StringParser and ExprParser pretend it is a name.
				Warn(TEXT("instruction_as_name"), Tok.Line, Tok.Literal);
				TSharedPtr<FNode> AsName = MakeNode(TEXT("variable"), Tok.Line);
				AsName->Name = Tok.Value;
				return AsName;
			}
			for (const TCHAR* Keyword : CoreKeywords)
			{
				if (Tok.Value == Keyword)
				{
					// ExprParser: a core keyword in an expression is "pretend this is not a keyword".
					Warn(TEXT("keyword_as_name"), Tok.Line, Tok.Literal);
					TSharedPtr<FNode> Node = MakeNode(TEXT("variable"), Tok.Line);
					Node->Name = Tok.Literal;
					return Node;
				}
			}
		}
		if (Tok.Kind == TEXT("special"))
		{
			Raise(TEXT("unexpected_special"), Tok.Line, Tok.Literal);
			return nullptr;
		}
		Raise(*FString::Printf(TEXT("unexpected_%s"), *Tok.Kind), Tok.Line, Tok.Literal);
		return nullptr;
	}

	/* What follows the arrow of "id->": a function, a group, or nothing at all (a stray arrow). */
	TSharedPtr<FNode> FParser::ExplicitAfterArrow(const FToken& Tok, const FString& RefId)
	{
		FToken Look;
		const bool bLook = Peek(Look);
		if (bAborted)
		{
			return nullptr;
		}
		if (bLook && Look.IsSpecial(TEXT("open")))
		{
			/* ExprParser: "if (mRefOp && code==Scanner::S_open) mOperators.push_back('(')" - the real files
			   use it, e.g. `if "id"->( OnDeath == 1 )`. */
			Next(Look);
			FToken InnerTok;
			const bool bInner = Next(InnerTok);
			if (bAborted)
			{
				return nullptr;
			}
			const TSharedPtr<FNode> Inner = Expression(bInner ? &InnerTok : nullptr, false);
			FToken Close;
			const bool bClose = Next(Close);
			if (bAborted)
			{
				return nullptr;
			}
			if (!Inner.IsValid() || !bClose || !Close.IsSpecial(TEXT("close")))
			{
				Raise(TEXT("unbalanced_paren"), Tok.Line, TEXT("->("));
				return nullptr;
			}
			Warn(TEXT("explicit_reference_group"), Tok.Line, RefId);
			TSharedPtr<FNode> Node = MakeNode(TEXT("group"), Tok.Line);
			Node->Expr = Inner;
			Node->Id = RefId;
			return Node;
		}
		if (bLook && Look.Kind == TEXT("keyword"))
		{
			const FExtension* Extension = FindExtension(Look.Value);
			if (Extension != nullptr)
			{
				if (FCString::Strcmp(Extension->Kind, TEXT("f")) == 0)
				{
					Next(Look);
					Result.Functions.Add(Look.Value);
					TArray<TSharedPtr<FNode>> CallArgs = Arguments(Extension->Args, Look);
					if (bAborted)
					{
						return nullptr;
					}
					TSharedPtr<FNode> Node = MakeNode(TEXT("call"), Tok.Line);
					Node->Name = Look.Value;
					Node->Id = RefId;
					Node->Type = Extension->Return;
					Node->Args = MoveTemp(CallArgs);
					return Node;
				}
				Warn(TEXT("stray_explicit_reference"), Tok.Line, RefId);
				TSharedPtr<FNode> Stray = MakeNode(TEXT("variable"), Tok.Line);
				Stray->Name = RefId;
				return Stray;
			}
		}
		if (bLook && Look.Kind == TEXT("name"))
		{
			Next(Look);
			TSharedPtr<FNode> Node = MakeNode(TEXT("member"), Tok.Line);
			Node->Id = RefId;
			Node->Member = Look.Value;
			return Node;
		}
		Warn(TEXT("stray_explicit_reference"), Tok.Line, RefId);
		TSharedPtr<FNode> Stray = MakeNode(TEXT("variable"), Tok.Line);
		Stray->Name = RefId;
		return Stray;
	}

	// Continue an expression that was built by hand (a member access in a set, an id.Member).
	TSharedPtr<FNode> FParser::ExpressionTail(const TSharedPtr<FNode>& Node, bool bInArguments, int32 Prec)
	{
		FToken Look;
		if (!Peek(Look))
		{
			return Node;
		}
		if (Look.IsNewline())
		{
			return Node;
		}
		// ExprParser::parseExpression reads the token it peeked, whatever it was, and only then looks for
		// the operators: the tree of a member access followed by an operator is what it gives.
		Next(Look);
		return OpLoop(Node, Prec, bInArguments);
	}

	FParseResult Parse(const FString& Source, const FString& Name, const FContext& Context, bool bEnd,
					   const TMap<FString, TCHAR>* Locals)
	{
		return FParser(Context, Locals).Run(Source, Name, bEnd);
	}
}
