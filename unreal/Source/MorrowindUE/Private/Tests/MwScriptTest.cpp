// Copyright (c) Morrowind Contributors. See LICENSE.

#include "Data/MwDialogue.h"
#include "Data/MwScript.h"
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Tests/MwTestUtil.h"

/* The front end of MWScript: Data/MwScript.cpp against the cases of tests/test_mwscript.py, which are the
   rules of vendor/OpenMW-src/components/compiler (scanner.cpp, lineparser.cpp, declarationparser.cpp,
   controlparser.cpp, exprparser.cpp, extensions0.cpp, parser.cpp).

   The second test is the whole of Morrowind.esm: every result script of the file, parsed here and compared
   with the tree dump the Python reference wrote to runtime/cache/reports/mwscript_parse.json. */

namespace MwScriptTest
{
	using namespace MwScript;

	// The tokens of a text as (kind, value) pairs, the way the Python test reads them. An error of the
	// scanner ends the list and is reported through bFailed.
	static TArray<TPair<FString, FString>> Tokens(const FString& Text, bool* OutFailed = nullptr)
	{
		TArray<TPair<FString, FString>> Out;
		FScanner Scanner(Text);
		FToken Token;
		while (Scanner.Next(Token))
		{
			Out.Add(TPair<FString, FString>(Token.Kind, Token.Value));
		}
		if (OutFailed != nullptr)
		{
			*OutFailed = Scanner.bError;
		}
		return Out;
	}

	static TArray<FString> TokenKinds(const TArray<TPair<FString, FString>>& In)
	{
		TArray<FString> Out;
		for (const TPair<FString, FString>& Pair : In)
		{
			Out.Add(Pair.Key);
		}
		return Out;
	}

	static TArray<FString> TokenValues(const TArray<TPair<FString, FString>>& In)
	{
		TArray<FString> Out;
		for (const TPair<FString, FString>& Pair : In)
		{
			Out.Add(Pair.Value);
		}
		return Out;
	}

	// The kinds of the top level statements of a parsed script.
	static TArray<FString> Kinds(const TArray<TSharedPtr<FNode>>& Body)
	{
		TArray<FString> Out;
		for (const TSharedPtr<FNode>& Node : Body)
		{
			Out.Add(Node->Kind);
		}
		return Out;
	}

	static FString Causes(const TArray<FNotice>& Notices)
	{
		TArray<FString> Out;
		for (const FNotice& Notice : Notices)
		{
			Out.Add(Notice.Cause);
		}
		return FString::Join(Out, TEXT(","));
	}

	static FString Functions(const FParseResult& Result)
	{
		return FString::Join(Result.Functions, TEXT(","));
	}

	// The kind of a node that may be missing: a parser that went wrong fails the comparison instead of
	// ending the editor run.
	static FString KindOf(const TSharedPtr<FNode>& Node)
	{
		return Node.IsValid() ? Node->Kind : FString();
	}

	// A node of a list that may be shorter than the test expects: an out of range index gives an empty
	// node, so a parser that went wrong fails the comparison instead of ending the editor run.
	static const TSharedPtr<FNode>& At(const TArray<TSharedPtr<FNode>>& Nodes, int32 Index)
	{
		static const TSharedPtr<FNode> Empty = MakeShared<FNode>();
		return Nodes.IsValidIndex(Index) ? Nodes[Index] : Empty;
	}

	// The value of one argument of an instruction, with the unary minus folded in, as the Python helper does.
	static FString FloatText(double Value)
	{
		// The shortest text that reads back as the same double.
		for (int32 Precision = 1; Precision <= 17; ++Precision)
		{
			const FString Text = FString::Printf(TEXT("%.*g"), Precision, Value);
			if (FCString::Atod(*Text) == Value)
			{
				return Text;
			}
		}
		return FString::Printf(TEXT("%.17g"), Value);
	}

	static FString ArgValue(const TSharedPtr<FNode>& Node)
	{
		if (!Node.IsValid())
		{
			return FString(TEXT("<none>"));
		}
		if (Node->Kind == TEXT("neg"))
		{
			return TEXT("-") + ArgValue(Node->Expr);
		}
		if (Node->Kind == TEXT("int"))
		{
			return FString::Printf(TEXT("%lld"), Node->IntValue);
		}
		if (Node->Kind == TEXT("float"))
		{
			return FloatText(Node->NumberValue);
		}
		if (!Node->Text.IsEmpty())
		{
			return Node->Text;
		}
		return Node->Name;
	}

	static FString ArgValues(const TArray<TSharedPtr<FNode>>& Args)
	{
		TArray<FString> Out;
		for (const TSharedPtr<FNode>& Arg : Args)
		{
			Out.Add(ArgValue(Arg));
		}
		return FString::Join(Out, TEXT(","));
	}

	// Where the ESM of the whole-file check is: <repo>/runtime/mw, and the Data Files folder of
	// config/paths.json for a worktree that has no runtime folder of its own.
	static FString MorrowindEsmPath()
	{
		const FString Repo = FPaths::Combine(FPaths::ProjectDir(), TEXT(".."));
		const FString Direct = FPaths::Combine(Repo, TEXT("runtime"), TEXT("mw"), TEXT("Morrowind.esm"));
		if (FPaths::FileExists(Direct))
		{
			return Direct;
		}
		FString Text;
		TSharedPtr<FJsonObject> Json;
		if (FFileHelper::LoadFileToString(Text, *FPaths::Combine(Repo, TEXT("config"), TEXT("paths.json")))
			&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid())
		{
			const FString DataDir = Json->GetStringField(TEXT("morrowind_data_path"));
			const FString Other = FPaths::Combine(DataDir, TEXT("Morrowind.esm"));
			if (FPaths::FileExists(Other))
			{
				return Other;
			}
		}
		return FString();
	}

	// The id that `mwscript_survey._parse_info` gives an INFO. The INAM of a dialogue entry is written as a
	// decimal string, which MwDialogue keeps as the id of the entry, while the survey reads the four bytes
	// the subrecord starts with as a little-endian number; the key of the report is built from that number.
	FString SurveyInfoId(const FString& Id)
	{
		uint32 Raw = 0;
		for (int32 i = 0; i < 4 && i < Id.Len(); ++i)
		{
			Raw |= (static_cast<uint32>(static_cast<uint8>(Id[i])) << (8 * i));
		}
		return FString::Printf(TEXT("%u"), Raw);
	}

	// The key of a row of the report without the number of the repeat: the topic and the index of the INFO.
	FString GroupKey(const FString& Key)
	{
		int32 At = 0;
		return Key.FindLastChar(TEXT('|'), At) ? Key.Left(At) : Key;
	}

	// The sha1 of the dump, which is what the report of mwscript.py keeps.
	static FString DumpHash(const TArray<TSharedPtr<FNode>>& Body)
	{
		const FString Text = DumpTree(Body);
		FTCHARToUTF8 Utf8(*Text);
		FSHA1 Hasher;
		Hasher.Update(reinterpret_cast<const uint8*>(Utf8.Get()), static_cast<uint64>(Utf8.Length()));
		const FSHAHash Digest = Hasher.Finalize();
		return Digest.ToString().ToLower();
	}
}

// --------------------------------------------------------------------------- the tokens and the statements

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptParseTest, "MorrowindUE.Data.MwScript.Parse", MW_TEST_FLAGS)

bool FMwScriptParseTest::RunTest(const FString&)
{
	using namespace MwScriptTest;

	// test_the_keyword_list_of_scanner_cpp
	const TArray<TPair<FString, FString>> Keywords = Tokens(
		TEXT("Begin End Short Long Float If EndIf Else ElseIf While EndWhile Return MessageBox Set To"));
	TArray<FString> WantKinds;
	for (const TCHAR* Keyword : CoreKeywords)
	{
		WantKinds.Add(TEXT("keyword"));
	}
	TestEqual(TEXT("every core keyword is a keyword"), TokenKinds(Keywords), WantKinds);
	TestEqual(TEXT("and lower-cased"), TokenValues(Keywords),
		TArray<FString>({ TEXT("begin"), TEXT("end"), TEXT("short"), TEXT("long"), TEXT("float"), TEXT("if"),
			TEXT("endif"), TEXT("else"), TEXT("elseif"), TEXT("while"), TEXT("endwhile"), TEXT("return"),
			TEXT("messagebox"), TEXT("set"), TEXT("to") }));

	// test_the_extension_keywords_come_from_extensions0_cpp
	const FExtension* Journal = FindExtension(TEXT("journal"));
	TestNotNull(TEXT("journal is an instruction"), Journal);
	if (Journal != nullptr)
	{
		TestEqual(TEXT("journal takes an id and a long"), FString(Journal->Args), FString(TEXT("cl")));
		TestEqual(TEXT("and is a statement"), FString(Journal->Kind), FString(TEXT("i")));
	}
	const FExtension* AddItem = FindExtension(TEXT("additem"));
	TestNotNull(TEXT("additem"), AddItem);
	if (AddItem != nullptr)
	{
		TestEqual(TEXT("additem takes an id, a long and an optional expression"), FString(AddItem->Args),
			FString(TEXT("clX")));
	}
	const FExtension* OnActivate = FindExtension(TEXT("onactivate"));
	TestNotNull(TEXT("onactivate is a function"), OnActivate);
	if (OnActivate != nullptr)
	{
		TestEqual(TEXT("returning long"), FString(OnActivate->Return), FString(TEXT("l")));
		TestEqual(TEXT("with no argument"), FString(OnActivate->Args), FString(TEXT("")));
	}
	const FExtension* GetHealth = FindExtension(TEXT("gethealth"));
	TestNotNull(TEXT("gethealth"), GetHealth);
	if (GetHealth != nullptr)
	{
		TestEqual(TEXT("gethealth returns a float"), FString(GetHealth->Return), FString(TEXT("f")));
		TestEqual(TEXT("and takes an optional string"), FString(GetHealth->Args), FString(TEXT("x")));
	}
	TestNull(TEXT("a name that is not in extensions0.cpp"), FindExtension(TEXT("frobnicate")));

	// test_comma_and_colon_are_whitespace_and_a_comment_ends_at_the_newline
	TestEqual(TEXT("',' is whitespace"), Tokens(TEXT("AddItem, \"ring\" 1")), Tokens(TEXT("AddItem \"ring\" 1")));
	TestEqual(TEXT("a ';' comment ends at the newline, which is still a token"),
		Tokens(TEXT("set x to 1 ; note\n")),
		TArray<TPair<FString, FString>>({ {TEXT("keyword"), TEXT("set")}, {TEXT("name"), TEXT("x")},
			{TEXT("keyword"), TEXT("to")}, {TEXT("int"), TEXT("1")}, {TEXT("newline"), TEXT("newline")} }));

	// test_the_sloppy_operators_of_the_real_files
	auto Specials = [](const FString& Text)
	{
		TArray<FString> Out;
		for (const TPair<FString, FString>& Pair : Tokens(Text))
		{
			if (Pair.Key == TEXT("special"))
			{
				Out.Add(Pair.Value);
			}
		}
		return Out;
	};
	const TArray<FString> OneEq({ TEXT("cmp_eq") });
	TestEqual(TEXT("a = is a =="), Specials(TEXT("a == b")), OneEq);
	TestEqual(TEXT("a bare = is a =="), Specials(TEXT("a = b")), OneEq);
	TestEqual(TEXT("= with a space"), Specials(TEXT("a =  b")), OneEq);
	TestEqual(TEXT("=> is =="), Specials(TEXT("a => b")), OneEq);
	TestEqual(TEXT("=< is =="), Specials(TEXT("a =< b")), OneEq);
	const TArray<FString> OneLe({ TEXT("cmp_le") });
	TestEqual(TEXT("a <="), Specials(TEXT("a <= b")), OneLe);
	TestEqual(TEXT("a <== is the same"), Specials(TEXT("a <== b")), OneLe);
	const TArray<FString> OneLt({ TEXT("cmp_lt") });
	TestEqual(TEXT("<> is <"), Specials(TEXT("a <> b")), OneLt);
	TestEqual(TEXT("<< is <"), Specials(TEXT("a << b")), OneLt);
	const TArray<FString> OneGt({ TEXT("cmp_gt") });
	TestEqual(TEXT(">< is >"), Specials(TEXT("a >< b")), OneGt);
	TestEqual(TEXT(">> is >"), Specials(TEXT("a >> b")), OneGt);
	TestEqual(TEXT("! = with a space"), Specials(TEXT("a ! = b")), TArray<FString>({ TEXT("cmp_ne") }));
	TestEqual(TEXT("the arrow"), Specials(TEXT("id->func")), TArray<FString>({ TEXT("ref") }));
	TestEqual(TEXT("[ and ] are ( and )"), Specials(TEXT("[ a ]")),
		TArray<FString>({ TEXT("open"), TEXT("close") }));

	const TPair<const TCHAR*, const TCHAR*> FinalOperators[] = {
		{TEXT("-"), TEXT("minus")},
		{TEXT("."), TEXT("member")},
		{TEXT("<="), TEXT("cmp_le")},
		{TEXT(">="), TEXT("cmp_ge")},
	};
	for (const auto& Example : FinalOperators)
	{
		FScanner Scanner(Example.Key);
		FToken Token;
		TestTrue(FString::Printf(TEXT("terminal %s produces its token"), Example.Key), Scanner.Next(Token));
		TestEqual(TEXT("terminal operator value"), Token.Value, FString(Example.Value));
		TestFalse(FString::Printf(TEXT("terminal %s is consumed once"), Example.Key), Scanner.Next(Token));
		TestFalse(FString::Printf(TEXT("terminal %s reaches EOF without an error"), Example.Key), Scanner.bError);
	}

	// test_names_quoted_names_and_names_that_start_with_a_digit
	TestEqual(TEXT("a quoted name keeps its comma"), Tokens(TEXT("\"Fargoth, Ring\"")),
		TArray<TPair<FString, FString>>({ {TEXT("name"), TEXT("Fargoth, Ring")} }));
	TestEqual(TEXT("a quoted keyword is still a keyword"), Tokens(TEXT("\"if\"")),
		TArray<TPair<FString, FString>>({ {TEXT("keyword"), TEXT("if")} }));
	{
		FScanner Scanner(TEXT("\"if\""));
		Scanner.bStrictKeywords = true;
		FToken Token;
		TArray<TPair<FString, FString>> Strict;
		while (Scanner.Next(Token))
		{
			Strict.Add(TPair<FString, FString>(Token.Kind, Token.Value));
		}
		TestEqual(TEXT("until the strict keywords of the messagebox line"), Strict,
			TArray<TPair<FString, FString>>({ {TEXT("name"), TEXT("if")} }));
	}
	TestEqual(TEXT("names may begin with a digit"), Tokens(TEXT("3d_item")),
		TArray<TPair<FString, FString>>({ {TEXT("name"), TEXT("3d_item")} }));
	TestEqual(TEXT("a backtick is part of a name"), Tokens(TEXT("a`b")),
		TArray<TPair<FString, FString>>({ {TEXT("name"), TEXT("a`b")} }));

	// test_a_dot_starts_a_float_or_a_member_and_a_bad_character_is_a_syntax_error
	TestEqual(TEXT("0.5 and .5 are floats"), Tokens(TEXT("0.5 .5")),
		TArray<TPair<FString, FString>>({ {TEXT("float"), TEXT("0.5")}, {TEXT("float"), TEXT("0.5")} }));
	TestEqual(TEXT("a dot between names is a member"), Tokens(TEXT("a.b")),
		TArray<TPair<FString, FString>>({ {TEXT("name"), TEXT("a")}, {TEXT("special"), TEXT("member")},
			{TEXT("name"), TEXT("b")} }));
	{
		bool bFailed = false;
		Tokens(TEXT("a & b"), &bFailed);
		TestTrue(TEXT("a character that is not a token is a syntax error"), bFailed);
	}
	{
		FScanner Scanner(TEXT("set x to \"abc"));
		FToken Token;
		while (Scanner.Next(Token))
		{
		}
		TestTrue(TEXT("a string that never closes is an error"), Scanner.bError);
		TestEqual(TEXT("and is named incomplete_string"), Scanner.Error.Cause, FString(TEXT("incomplete_string")));
	}
	{
		FScanner Scanner(TEXT("MessageBox \"a\nb\" \"Ok\""));
		FToken Token;
		TestTrue(TEXT("the messagebox keyword"), Scanner.Next(Token) && Token.IsKeyword(TEXT("messagebox")));
		TestTrue(TEXT("lets a quoted string run over a newline"), Scanner.Next(Token));
		TestEqual(TEXT("and reads the whole string as one name"), Token.Kind, FString(TEXT("name")));
	}

	// test_a_script_is_begin_the_body_and_end_and_nothing_after_it
	{
		const FParseResult Result = Parse(TEXT("Begin T\n short x\n set x to 1\nEnd T\n garbage after"),
			TEXT("T"));
		TestTrue(TEXT("the script parses"), Result.Ok());
		TestEqual(TEXT("its name"), Result.Name, FString(TEXT("T")));
		TestEqual(TEXT("two statements"), Kinds(Result.Body),
			TArray<FString>({ TEXT("declare"), TEXT("set") }));
		TestEqual(TEXT("one local"), Result.Locals, TArray<FString>({ TEXT("x") }));
	}

	// test_the_script_name_may_hold_a_dash_or_be_a_keyword
	TestTrue(TEXT("a name with a dash"), Parse(TEXT("Begin BILL_TT_Bulfim_gra-Shugharz\nEnd")).Ok());
	TestEqual(TEXT("and a keyword as the name of the script"),
		Parse(TEXT("Begin if\n short x\nEnd")).Name, FString(TEXT("if")));

	// test_if_elseif_else_endif_and_while_endwhile_nest
	{
		const FParseResult Result = Parse(TEXT(
			"Begin T\n"
			" short i\n"
			" if (i == 0)\n"
			"  Journal Ring 10\n"
			" elseif (i == 1)\n"
			"  AddTopic \"Ring\"\n"
			" else\n"
			"  set i to 0\n"
			" endif\n"
			" while (i < 3)\n"
			"  set i to i + 1\n"
			" endwhile\n"
			"End T"), TEXT("T"));
		TestTrue(TEXT("the nested blocks parse"), Result.Ok());
		TestEqual(TEXT("three statements"), Kinds(Result.Body),
			TArray<FString>({ TEXT("declare"), TEXT("if"), TEXT("while") }));
		TestEqual(TEXT("two clauses and an else"), At(Result.Body, 1)->Clauses.Num(), 2);
		TestTrue(TEXT("the else is there"), At(Result.Body, 1)->Else.IsValid());
		TestEqual(TEXT("the while"), At(Result.Body, 2)->Kind, FString(TEXT("while")));
		TestEqual(TEXT("the functions it used"), Functions(Result), FString(TEXT("journal,addtopic")));
	}

	// test_set_takes_a_local_a_global_and_the_member_of_an_explicit_reference
	{
		FContext Context;
		Context.bIdsKnown = true;
		Context.bGlobalsKnown = true;
		Context.Ids.Add(TEXT("carnius magius"));
		Context.Ids.Add(TEXT("fargoth"));
		Context.Globals.Add(TEXT("chargenstate"));
		const FParseResult Result = Parse(TEXT(
			"Begin T\n short x\n set x to x + 1\n set CharGenState to 10\n"
			" set \"Carnius Magius\".picks to 6\n set Fargoth->GetDisposition to 50\nEnd T"),
			TEXT("T"), Context);
		TestTrue(TEXT("the four sets parse"), Result.Ok());
		TArray<FString> Targets;
		for (const TSharedPtr<FNode>& Node : Result.Body)
		{
			if (Node->Kind == TEXT("set"))
			{
				Targets.Add(Node->Target->Kind);
			}
		}
		TestEqual(TEXT("a local, a global, a member of an id and a variable written through a reference"),
			Targets, TArray<FString>({ TEXT("variable"), TEXT("variable"), TEXT("member"), TEXT("variable") }));
	}

	// test_an_explicit_reference_takes_an_instruction_a_function_or_a_group
	{
		const FParseResult Result = Parse(TEXT(
			"Begin T\n Player->ModDisposition 10\n if \"id\"->( OnDeath == 1 )\n endif\n"
			" set v to \"id\"->GetHealth\nEnd T"), TEXT("T"));
		TestTrue(TEXT("the three forms parse"), Result.Ok());
		TestEqual(TEXT("an instruction with the reference in front"), At(Result.Body, 0)->Kind,
			FString(TEXT("instruction")));
		TestEqual(TEXT("and its id"), At(Result.Body, 0)->Id, FString(TEXT("Player")));
		TestEqual(TEXT("the functions it used"), Functions(Result),
			FString(TEXT("moddisposition,ondeath,gethealth")));
	}

	// test_arguments_are_positional_and_read_by_their_kind
	{
		const FParseResult Wide = Parse(TEXT("Begin T\n aiwander 4 3 6 8 0 0 0 0 0 0 0 0\nEnd T"), TEXT("T"));
		TestTrue(TEXT("aiwander takes its twelve arguments"), Wide.Ok());
		TestEqual(TEXT("twelve"), At(Wide.Body, 0)->Args.Num(), 12);
		const FParseResult Journal2 = Parse(TEXT("Begin T\n Journal \"MS_FargothRing\" 100\nEnd T"), TEXT("T"));
		TestEqual(TEXT("the 'c' of Journal is an id"), At(At(Journal2.Body, 0)->Args, 0)->Kind, FString(TEXT("id")));
		TestEqual(TEXT("with the name the scanner read"), At(At(Journal2.Body, 0)->Args, 0)->Text,
			FString(TEXT("MS_FargothRing")));
		TestEqual(TEXT("and the 'l' is the number"), ArgValue(At(At(Journal2.Body, 0)->Args, 1)), FString(TEXT("100")));
	}

	// test_an_argument_expression_ends_at_a_comparison
	{
		const FParseResult Result = Parse(TEXT("Begin T\n AddItem \"ring\" 1 == 2\nEnd T"), TEXT("T"));
		TestTrue(TEXT("the comparison is not part of the argument"), Result.Ok());
		TestEqual(TEXT("one argument, the 1"), ArgValue(At(At(Result.Body, 0)->Args, 1)), FString(TEXT("1")));
		TestEqual(TEXT("on the second line"), At(Result.Body, 0)->Line, 2);
	}

	// test_the_precedence_of_exprparser_cpp
	auto ValueOf = [](const FString& Text) -> TSharedPtr<FNode>
	{
		const FParseResult Result = Parse(TEXT("Begin T\n set x to ") + Text + TEXT("\nEnd T"), TEXT("T"));
		const TSharedPtr<FNode> Stmt = At(Result.Body, 0);
		return Stmt->Value.IsValid() ? Stmt->Value : MakeShared<FNode>();
	};
	TestEqual(TEXT("1 + 2 * 3 is a plus"), ValueOf(TEXT("1 + 2 * 3"))->Name, FString(TEXT("plus")));
	TestEqual(TEXT("1 * 2 + 3 is a plus"), ValueOf(TEXT("1 * 2 + 3"))->Name, FString(TEXT("plus")));
	TestEqual(TEXT("1 == 2 + 3 is a comparison"), ValueOf(TEXT("1 == 2 + 3"))->Name, FString(TEXT("cmp_eq")));
	TestEqual(TEXT("(1 + 2) * 3 is a times"), ValueOf(TEXT("(1 + 2) * 3"))->Name, FString(TEXT("mult")));
	TestEqual(TEXT("-1 + 2 is a plus"), ValueOf(TEXT("-1 + 2"))->Name, FString(TEXT("plus")));
	TestEqual(TEXT("with the minus on the left"), KindOf(ValueOf(TEXT("-1 + 2"))->Left), FString(TEXT("neg")));

	// test_messagebox_takes_a_message_and_its_buttons
	{
		const FParseResult Result = Parse(TEXT("Begin T\n MessageBox \"Take this\" \"Yes\" \"No\"\nEnd T"),
			TEXT("T"));
		TestTrue(TEXT("the messagebox parses"), Result.Ok());
		TestEqual(TEXT("the message"), At(Result.Body, 0)->Message, FString(TEXT("Take this")));
		TestEqual(TEXT("and the buttons"), At(Result.Body, 0)->Buttons,
			TArray<FString>({ TEXT("Yes"), TEXT("No") }));
	}

	// test_keywords_are_allowed_as_names_where_openmw_allows_them
	{
		const FParseResult Result = Parse(TEXT("Begin T\n short end\n float if\n set end to 1\n set to to 2\nEnd T"),
			TEXT("T"));
		TestTrue(TEXT("a keyword is a name in a declaration and on the left of a set"), Result.Ok());
		TestEqual(TEXT("the two locals"), Result.Locals, TArray<FString>({ TEXT("end"), TEXT("if") }));
		TArray<FString> Names;
		for (const TSharedPtr<FNode>& Node : Result.Body)
		{
			if (Node->Kind == TEXT("set"))
			{
				Names.Add(Node->Target->Name);
			}
		}
		TestEqual(TEXT("and keep their case"), Names, TArray<FString>({ TEXT("end"), TEXT("to") }));
		bool bAllKeyword = true;
		for (const FNotice& Warning : Result.Warnings)
		{
			bAllKeyword = bAllKeyword && Warning.Cause == TEXT("keyword_as_variable_name");
		}
		TestTrue(TEXT("every warning is the keyword used as a name"), bAllKeyword);
	}

	// test_a_comma_between_arguments_is_whitespace_that_splits_them
	{
		const FParseResult Result = Parse(TEXT("Begin CharGen\n Player->PositionCell 61,-135, 24, 340, "
			"\"Imperial Prison Ship\"\nEnd CharGen"), TEXT("CharGen"));
		TestTrue(TEXT("the CharGen line parses"), Result.Ok());
		TestEqual(TEXT("as positioncell"), At(Result.Body, 0)->Name, FString(TEXT("positioncell")));
		TestEqual(TEXT("on the reference Player"), At(Result.Body, 0)->Id, FString(TEXT("Player")));
		TestEqual(TEXT("five arguments"), ArgValues(At(Result.Body, 0)->Args),
			FString(TEXT("61,-135,24,340,Imperial Prison Ship")));
	}

	// test_a_comma_after_the_instruction_name_is_whitespace_too
	{
		const FParseResult Result = Parse(TEXT("Begin T\n Player->PositionCell, 2077.101, -785.586, -752, 270, "
			"\"Druscashti, Upper Level\"\nEnd T"), TEXT("T"));
		TestTrue(TEXT("the comma behind the name is dropped"), Result.Ok());
		TestEqual(TEXT("and the four floats are the four 'f'"), ArgValues(At(Result.Body, 0)->Args),
			FString(TEXT("2077.101,-785.586,-752,270,Druscashti, Upper Level")));
	}

	// test_a_comma_inside_a_cell_name_stays_inside_the_string
	{
		const FParseResult Result = Parse(TEXT("Begin T\n \"aryni orethi\"->PositionCell 100 310 -940 260 "
			"\"Indarys Manor, Raram's House\"\nEnd T"), TEXT("T"));
		TestTrue(TEXT("the cell name with a comma parses"), Result.Ok());
		const TArray<TSharedPtr<FNode>>& Args = At(Result.Body, 0)->Args;
		TestEqual(TEXT("the four numbers"), ArgValues(TArray<TSharedPtr<FNode>>(Args.GetData(), 4)),
			FString(TEXT("100,310,-940,260")));
		TestEqual(TEXT("and the id with its comma"), At(Args, 4)->Text,
			FString(TEXT("Indarys Manor, Raram's House")));
	}

	// test_a_minus_between_two_numbers_starts_the_next_argument
	{
		const FParseResult Travel = Parse(TEXT("Begin T\n AITravel -26 -660 -750 0\nEnd T"), TEXT("T"));
		TestTrue(TEXT("AITravel reads four arguments"), Travel.Ok());
		TestEqual(TEXT("not one expression"), ArgValues(At(Travel.Body, 0)->Args),
			FString(TEXT("-26,-660,-750,0")));
		const FParseResult Position = Parse(TEXT("Begin T\n \"sharn gra-muzgob\"->position 488 -1676 -727 0\nEnd T"),
			TEXT("T"));
		TestTrue(TEXT("and the same for position"), Position.Ok());
		TestEqual(TEXT("four arguments"), ArgValues(At(Position.Body, 0)->Args),
			FString(TEXT("488,-1676,-727,0")));
	}

	// test_a_comma_separated_travel_line_is_three_arguments
	{
		const FParseResult Result = Parse(TEXT("Begin T\n Fargoth->AiTravel -11468.595,-71511.531,173.728\nEnd T"),
			TEXT("T"));
		TestTrue(TEXT("the three floats of AiTravel"), Result.Ok());
		TestEqual(TEXT("on the reference Fargoth"), At(Result.Body, 0)->Id, FString(TEXT("Fargoth")));
		TestEqual(TEXT("and the optional ones left out"), ArgValues(At(Result.Body, 0)->Args),
			FString(TEXT("-11468.595,-71511.531,173.728")));
	}

	// test_mult_and_div_continue_an_argument_but_plus_and_minus_do_not
	{
		const FParseResult Times = Parse(TEXT("Begin T\n Position 1 * 2 3 4 5\nEnd T"), TEXT("T"));
		TestTrue(TEXT("Position with a times"), Times.Ok());
		TestEqual(TEXT("the first argument is 1 * 2"), At(At(Times.Body, 0)->Args, 0)->Kind, FString(TEXT("binary")));
		TestEqual(TEXT("a times"), At(At(Times.Body, 0)->Args, 0)->Name, FString(TEXT("mult")));
		TestEqual(TEXT("and the rest follow"), ArgValues(TArray<TSharedPtr<FNode>>(At(Times.Body, 0)->Args.GetData() + 1, 3)),
			FString(TEXT("3,4,5")));
		const FParseResult Plus = Parse(TEXT("Begin T\n Position 1 + 2 3 4 5\nEnd T"), TEXT("T"));
		TestTrue(TEXT("Position with a plus"), Plus.Ok());
		TestEqual(TEXT("the plus starts a new argument"), ArgValues(TArray<TSharedPtr<FNode>>(At(Plus.Body, 0)->Args.GetData(), 4)),
			FString(TEXT("1,2,3,4")));
		TestEqual(TEXT("and the fifth is the discarded 'z'"), At(At(Plus.Body, 0)->Args, 4)->Kind,
			FString(TEXT("discarded")));
	}

	// test_three_numbers_and_a_cell_name_is_still_an_error
	{
		const FParseResult Result = Parse(TEXT("Begin T\n PositionCell 61,-135,8 \"cell\"\nEnd T"), TEXT("T"));
		TestFalse(TEXT("three numbers and a cell name do not parse"), Result.Ok());
		TestEqual(TEXT("with the missing argument of positioncell"), Causes(Result.Errors),
			FString(TEXT("missing_argument")));
	}

	// test_the_failures_are_named_the_way_openmw_words_them
	TestEqual(TEXT("an incomplete string"),
		Causes(Parse(TEXT("Begin T\n Choice \"a' 1 \"b\" 2\nEnd T"), TEXT("T")).Errors),
		FString(TEXT("incomplete_string")));
	TestEqual(TEXT("a set without its to"), Causes(Parse(TEXT("Begin T\n set x 1\nEnd T"), TEXT("T")).Errors),
		FString(TEXT("missing_to")));
	{
		const FParseResult Result = Parse(TEXT("Begin T\n if ( a )\nEnd T"), TEXT("T"));
		const FString Cause = Causes(Result.Errors);
		TestTrue(TEXT("an if that never ends"), Cause.Contains(TEXT("unterminated_if")) || Cause.Contains(TEXT("end_of_file")));
	}
	{
		FContext Context;
		Context.bIdsKnown = true;
		Context.bGlobalsKnown = true;
		TestEqual(TEXT("a name that is neither a local, a global nor an id"),
			Causes(Parse(TEXT("Begin T\n frobnicate 1\nEnd T"), TEXT("T"), Context).Errors),
			FString(TEXT("unexpected_name")));
	}

	// test_the_warnings_openmw_only_logs
	{
		FContext Context;
		Context.bIdsKnown = true;
		Context.bGlobalsKnown = true;
		const FParseResult Result = Parse(TEXT("Begin T\n short x\n short x\n set unknown_thing to 1\nEnd T"),
			TEXT("T"), Context);
		TestTrue(TEXT("the script still parses"), Result.Ok());
		TestTrue(TEXT("and the unknown variable is a warning"),
			Causes(Result.Warnings).Contains(TEXT("unknown_variable")));
	}

	// The ring quest's result script: the five lines that end it, as a result script (no End).
	{
		const FString Text = TEXT("Journal \"MS_FargothRing\" 100\n")
			TEXT("AddItem \"Ring of Perfection\" 1\n")
			TEXT("player->RemoveItem \"Ring of Perfection\" 1\n")
			TEXT("Set state to 6\n")
			TEXT("player->ModDisposition 20\n")
			TEXT("arrille->ModDisposition 20");
		const FParseResult Result = Parse(Text, TEXT("ring"), FContext(), false);
		TestTrue(TEXT("the result script parses"), Result.Ok());
		TestEqual(TEXT("six statements"), Kinds(Result.Body),
			TArray<FString>({ TEXT("instruction"), TEXT("instruction"), TEXT("instruction"), TEXT("set"),
				TEXT("instruction"), TEXT("instruction") }));
		TestEqual(TEXT("the functions it used"), Functions(Result),
			FString(TEXT("journal,additem,removeitem,moddisposition,moddisposition")));
		TestEqual(TEXT("the first argument of Journal"), At(At(Result.Body, 0)->Args, 0)->Text,
			FString(TEXT("MS_FargothRing")));
		TestEqual(TEXT("the reference of the third"), At(Result.Body, 2)->Id, FString(TEXT("player")));
		TestEqual(TEXT("and of the last"), At(Result.Body, 5)->Id, FString(TEXT("arrille")));
		// Without the locals of the script of Fargoth, the name the Set writes is not a variable.
		FContext Strict;
		Strict.bIdsKnown = true;
		Strict.bGlobalsKnown = true;
		const FParseResult NoLocals = Parse(Text, TEXT("ring"), Strict, false);
		bool bFound = false;
		for (const FNotice& Warning : NoLocals.Warnings)
		{
			bFound = bFound || (Warning.Cause == TEXT("unknown_variable") && Warning.Line == 4
				&& Warning.Text == TEXT("state"));
		}
		TestTrue(TEXT("and the reference reports it as an unknown variable"), bFound);
		TMap<FString, TCHAR> ActorLocals;
		ActorLocals.Add(TEXT("state"), TEXT('s'));
		const FParseResult WithLocals = Parse(Text, TEXT("ring"), Strict, false, &ActorLocals);
		TestTrue(TEXT("with the locals of the actor it is one"), WithLocals.Ok());
		for (const FNotice& Warning : WithLocals.Warnings)
		{
			TestNotEqual(TEXT("no unknown variable left"), Warning.Cause, FString(TEXT("unknown_variable")));
		}
	}

	// The dump: the same text mwscript.py's dump_tree writes, which is what the whole-ESM check compares.
	{
		const FParseResult Result = Parse(TEXT(
			"Begin T\n short i\n if (i == 0)\n  Journal \"MS_FargothRing\" 100\n elseif i == 1\n"
			"  AddTopic \"Ring\"\n else\n  set i to i + 1\n endif\nEnd T"), TEXT("T"));
		TestEqual(TEXT("the dump of an if with its clauses and its else"), DumpTree(Result),
			FString(TEXT("declare type=short name=i line=2\n"
				"if line=3\n"
				"  clause implied=0\n"
				"    test group explicit=\"\" line=3\n"
				"      expr binary op=cmp_eq line=3\n"
				"        left variable name=i line=3\n"
				"        right int value=0 line=3\n"
				"    body instruction name=journal explicit=\"\" line=4\n"
				"      arg id value=MS_FargothRing\n"
				"      arg int value=100 line=4\n"
				"  clause implied=0\n"
				"    test binary op=cmp_eq line=5\n"
				"      left variable name=i line=5\n"
				"      right int value=1 line=5\n"
				"    body instruction name=addtopic explicit=\"\" line=6\n"
				"      arg string value=Ring\n"
				"  else set line=8\n"
				"    target variable name=i\n"
				"    value binary op=plus line=8\n"
				"      left variable name=i line=8\n"
				"      right int value=1 line=8")));
	}
	{
		const FParseResult Result = Parse(TEXT(
			"Begin T\n MessageBox \"Take this\" \"Yes\" \"No\"\n"
			" Player->PositionCell 61,-135, 24, 340, \"Imperial Prison Ship\"\nEnd T"), TEXT("T"));
		TestEqual(TEXT("the dump of a messagebox and of the comma separated PositionCell"), DumpTree(Result),
			FString(TEXT("messagebox message=\"Take this\" button=Yes button=No line=2\n"
				"instruction name=positioncell explicit=Player line=3\n"
				"  arg int value=61 line=3\n"
				"  arg neg line=3\n"
				"    expr int value=135 line=3\n"
				"  arg int value=24 line=3\n"
				"  arg int value=340 line=3\n"
				"  arg id value=\"Imperial Prison Ship\"")));
	}
	{
		const FParseResult Result = Parse(TEXT("Begin T\n while i < 3\n  set i to i * 2\n  return\n endwhile\nEnd T"),
			TEXT("T"));
		TestEqual(TEXT("the dump of a while with two statements"), DumpTree(Result),
			FString(TEXT("while line=2\n"
				"  test binary op=cmp_lt line=2\n"
				"    left variable name=i line=2\n"
				"    right int value=3 line=2\n"
				"  body set line=3\n"
				"    target variable name=i\n"
				"    value binary op=mult line=3\n"
				"      left variable name=i line=3\n"
				"      right int value=2 line=3\n"
				"  body return line=4")));
	}
	return true;
}

// --------------------------------------------------------------------------- every result script of the ESM

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMwScriptEsmTest, "MorrowindUE.Data.MwScript.ResultScripts", MW_TEST_FLAGS)

bool FMwScriptEsmTest::RunTest(const FString&)
{
	using namespace MwScriptTest;

	// The report the Python reference writes: pytest writes it (tests/test_mwscript.py), and the ue check
	// runs the same command before the tests, so a worktree that never ran either is missing it.
	const FString ReportPath = FPaths::ConvertRelativePathToFull(FPaths::Combine(
		FPaths::ProjectDir(), TEXT(".."), TEXT("runtime"), TEXT("cache"), TEXT("reports"),
		TEXT("mwscript_parse.json")));
	if (!FPaths::FileExists(ReportPath))
	{
		AddWarning(TEXT("no runtime/cache/reports/mwscript_parse.json: the whole-ESM parse check is skipped. "
			"Write it with python tools/tes3tool/mwscript.py --parse-report <Morrowind.esm> (pytest and the "
			"ue check both do that)"));
		return true;
	}
	const FString EsmPath = MorrowindEsmPath();
	if (EsmPath.IsEmpty())
	{
		AddWarning(TEXT("no Morrowind.esm: the result scripts are not parsed"));
		return true;
	}

	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (!TestTrue(TEXT("the report reads"),
		FFileHelper::LoadFileToString(Text, *ReportPath)
		&& FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json) && Json.IsValid()))
	{
		return false;
	}

	struct FExpected
	{
		bool bParsed = false;
		FString Cause;
		FString Hash;
		FString Dump;
	};
	/* The rows of the report, grouped by the topic and the index of the INFO. The INAM index of an INFO is
	   not unique in the file, and the two sides walk the INFOs in different orders - the survey in the order
	   of the records, the store in the order of the chain of each topic - so a row is matched by the set of
	   what was parsed under that key, not by which of the repeats it is. */
	TMap<FString, TArray<FExpected>> Expected;
	int32 ExpectedParsed = 0;
	int32 ReportRows = 0;
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("rows")))
	{
		const TSharedPtr<FJsonObject> Row = Value->AsObject();
		FExpected One;
		One.bParsed = Row->GetBoolField(TEXT("parsed"));
		if (One.bParsed)
		{
			++ExpectedParsed;
		}
		else
		{
			One.Cause = Row->GetStringField(TEXT("cause"));
		}
		One.Hash = Row->GetStringField(TEXT("hash"));
		Expected.FindOrAdd(GroupKey(Row->GetStringField(TEXT("key")))).Add(One);
		++ReportRows;
	}
	TestEqual(TEXT("the scripts of the report"), static_cast<int32>(Json->GetNumberField(TEXT("scripts"))),
		ReportRows);
	TestEqual(TEXT("and the ones it says parsed"), static_cast<int32>(Json->GetNumberField(TEXT("parsed"))),
		ExpectedParsed);

	MwDialogue::FStore Store;
	FString Error;
	if (!TestTrue(TEXT("Morrowind.esm reads"), MwDialogue::AddEsm(Store, EsmPath, Error)))
	{
		return false;
	}

	/* Every INFO of the file, in the order of its topic chain, parsed the way a result script is parsed:
	   no "End" at the end and an empty Context, which is what mwinterp.survey and DialogueManager::compile
	   do. The locals of the script of the speaker are left out: with no id table every name is taken for an
	   id, so they change neither the tree nor the errors (mwscript.py reads them the same way). */
	int32 Scripts = 0;
	int32 Parsed = 0;
	TMap<FString, TArray<FExpected>> Got;
	TArray<FString> Mismatches;
	for (const FString& Key : Store.Order)
	{
		const MwDialogue::FDialogue* Topic = Store.Topics.Find(Key);
		if (Topic == nullptr)
		{
			continue;
		}
		for (const MwDialogue::FInfo& Info : Topic->Infos)
		{
			if (Info.ResultScript.IsEmpty())
			{
				continue;
			}
			++Scripts;
			const FParseResult Result = Parse(Info.ResultScript, Topic->Id, FContext(), false, nullptr);
			FExpected One;
			One.bParsed = Result.Ok();
			if (One.bParsed)
			{
				++Parsed;
			}
			else if (Result.Errors.Num() > 0)
			{
				One.Cause = Result.Errors[0].Cause;
			}
			One.Hash = DumpHash(Result.Body);
			One.Dump = DumpTree(Result.Body);
			Got.FindOrAdd(Key + TEXT("|") + SurveyInfoId(Info.Id)).Add(One);
		}
	}

	/* Compare the two sides key by key: the same number of INFOs under a key, and the same parsed flags,
	   causes and dump hashes as a multiset. */
	auto SortRows = [](TArray<FExpected>& Rows) {
		Rows.Sort([](const FExpected& A, const FExpected& B) {
			if (A.bParsed != B.bParsed) { return A.bParsed; }
			if (A.Cause != B.Cause) { return A.Cause < B.Cause; }
			return A.Hash < B.Hash;
		});
	};
	for (TPair<FString, TArray<FExpected>>& Pair : Expected)
	{
		SortRows(Pair.Value);
		TArray<FExpected>* Have = Got.Find(Pair.Key);
		if (Have == nullptr)
		{
			Mismatches.Add(FString::Printf(TEXT("INFO %s: not parsed by C++"), *Pair.Key));
			continue;
		}
		SortRows(*Have);
		if (Have->Num() != Pair.Value.Num())
		{
			Mismatches.Add(FString::Printf(TEXT("INFO %s: %d result scripts in the store, %d in the report"),
				*Pair.Key, Have->Num(), Pair.Value.Num()));
		}
		const int32 Both = FMath::Min(Have->Num(), Pair.Value.Num());
		for (int32 i = 0; i < Both; ++i)
		{
			const FExpected& Want = Pair.Value[i];
			const FExpected& HaveOne = (*Have)[i];
			if (Want.Hash == HaveOne.Hash && Want.bParsed == HaveOne.bParsed && Want.Cause == HaveOne.Cause)
			{
				continue;
			}
			Mismatches.Add(FString::Printf(TEXT("INFO %s: parsed %s cause %s, the report says parsed %s cause %s\n%s\nthe C++ dump above, the report hash %s"),
				*Pair.Key, HaveOne.bParsed ? TEXT("yes") : TEXT("no"), *HaveOne.Cause,
				Want.bParsed ? TEXT("yes") : TEXT("no"), *Want.Cause, *HaveOne.Dump, *Want.Hash));
		}
	}
	for (const TPair<FString, TArray<FExpected>>& Pair : Got)
	{
		if (!Expected.Contains(Pair.Key))
		{
			Mismatches.Add(FString::Printf(TEXT("INFO %s: not in the report"), *Pair.Key));
		}
	}

	TestEqual(TEXT("every result script of the file is in the store"), Scripts, ReportRows);
	TestEqual(TEXT("and the same number parsed"), Parsed, ExpectedParsed);
	if (Mismatches.Num() > 0)
	{
		UE_LOG(LogTemp, Error, TEXT("MwScript: %d of %d result scripts differ from the Python reference"),
			Mismatches.Num(), Scripts);
		for (int32 i = 0; i < FMath::Min(Mismatches.Num(), 10); ++i)
		{
			// The first ten with both dumps: the C++ dump in full, the reference by its hash.
			AddError(FString::Printf(TEXT("MwScript: %s"), *Mismatches[i]));
		}
	}
	TestEqual(TEXT("no result script differs from the reference"), Mismatches.Num(), 0);
	return true;
}
