// Copyright (c) Morrowind Contributors. See LICENSE.

#pragma once

#include "CoreMinimal.h"

/* The front end of MWScript: the scanner and the parser of vendor/OpenMW-src/components/compiler, ported
   from the Python reference tools/tes3tool/mwscript.py (roadmap step 24, decision 1 of
   docs/design/2026-10-22-runtime-step24-scripts-design.md: the parser builds a tree and the interpreter
   walks it, there is no bytecode).

   The tokens are those of scanner.cpp, the statements those of lineparser.cpp, declarationparser.cpp and
   controlparser.cpp, the expressions those of exprparser.cpp with its precedence and its "rotten syntax"
   of arguments, and the functions and instructions those of extensions0.cpp. The wording of the errors is
   the wording of parser.cpp, so a failure can be named the same on both sides.

   The tree is plain structs: FNode has a kind and the fields the Python nodes of mwscript.py have. There
   are no UObjects here, and nothing runs: this is only the parse. MwScript::DumpTree writes the tree as
   canonical text, the same text dump_tree of mwscript.py writes, which is what lets the two be compared
   over every result script of Morrowind.esm (Tests/MwScriptTest.cpp). */

namespace MwScript
{
	// --------------------------------------------------------------------------- the tokens

	// The specials of scanner.hpp: S_newline, S_open, S_close, S_member, S_ref, S_cmpEQ, S_cmpNE, S_cmpLT,
	// S_cmpLE, S_cmpGT, S_cmpGE, S_minus, S_plus, S_mult, S_div. The kind of a token is one of "newline",
	// "int", "float", "name", "keyword", "special"; the Value of a special is the name of that special.
	struct FToken
	{
		FString Kind;
		// The value as text: the name, the keyword, the name of the special, or the digits of a number.
		FString Value;
		// The text the scanner read, the way OpenMW keeps it: a name keeps its case here.
		FString Literal;
		int32 Line = 0;
		int32 Col = 0;
		// The number behind an "int" or a "float".
		int64 IntValue = 0;
		double NumberValue = 0.0;

		bool IsNewline() const { return Kind == TEXT("newline"); }
		bool IsSpecial(const TCHAR* Name) const { return Kind == TEXT("special") && Value == Name; }
		bool IsKeyword(const TCHAR* Name) const { return Kind == TEXT("keyword") && Value == Name; }
	};

	// One error or warning: the cause parser.cpp words it with, the line it happened on, and the text.
	struct FNotice
	{
		FString Cause;
		int32 Line = 0;
		FString Text;
	};

	// The keywords of scanner.cpp: sKeywords[], in the order of the enum of scanner.hpp.
	const TCHAR* const CoreKeywords[] = {
		TEXT("begin"), TEXT("end"), TEXT("short"), TEXT("long"), TEXT("float"), TEXT("if"), TEXT("endif"),
		TEXT("else"), TEXT("elseif"), TEXT("while"), TEXT("endwhile"), TEXT("return"), TEXT("messagebox"),
		TEXT("set"), TEXT("to"),
	};

	/* One function or instruction of extensions0.cpp: the lower-cased name, "f" for a function an
	   expression can use and "i" for an instruction that is a statement of its own, the type a function
	   returns ("l" or "f"), and the kinds of its arguments - the string ExprParser::parseArguments is
	   given: 'l' long and 'f' float are expressions,
	   'S' a string, 'c' a case sensitive id, 'x' an optional string, 'X' an optional expression, 'z' a
	   discarded token, 'j' junk, and '/' starts the arguments that may be left out. bConsoleOnly marks the
	   keywords of the Console and User namespaces, which OpenMW registers only for the console; the parser
	   reads them the same way, so the flag is only there to keep the table honest. */
	struct FExtension
	{
		const TCHAR* Name;
		const TCHAR* Kind;
		// The type the function returns: "l" or "f"; an instruction returns nothing.
		const TCHAR* Return;
		const TCHAR* Args;
		bool bConsoleOnly;
	};

	// The table by lower-cased name, built once; null when the name is not a function or an instruction.
	const FExtension* FindExtension(const FString& Name);

	// --------------------------------------------------------------------------- the scanner

	/* The tokenizer of scanner.cpp, one token at a time, with the one token putback OpenMW has. Two modes
	   come from the parser: bExpectName, where a token may start with a digit and a '.' or a '-' starts a
	   tolerant name, and bIgnoreNewline, which the messagebox keyword turns on because "the Russian
	   localization and some mods use a quirk ... to implement multiline messageboxes". */
	class FScanner
	{
	public:
		explicit FScanner(const FString& Text);

		// The next token. False at the end of the text, or after an error, which is in Error.
		bool Next(FToken& OutToken);
		// Put the last token back: OpenMW's scanner puts back exactly one token.
		void Unget(const FToken& Token);

		void EnableExpectName() { bExpectName = true; }
		/* The tail of Scanner::scan (scanner.cpp:590-594): `while (scanToken (parser)); mExpectName = false;`.
		   parseArguments reads every argument with one scan call (exprparser.cpp:642 for a 'c', :702 for an
		   expression), so the expect-name mode of a 'c' argument does not outlive it: the `0.4` and the `1.0`
		   of `PlayLoopSound3DVP "Boat Creak" 0.4, 1.0` ("cff", extensions0.cpp:376) reach scanInt and
		   scanFloat (scanner.cpp:131-139 and 172-174) and are the volume and the pitch. */
		void EndArgument() { bExpectName = false; }
		void EnableIgnoreNewlines() { bIgnoreNewline = true; }

		bool bExpectName = false;
		bool bTolerantNames = false;
		bool bIgnoreNewline = false;
		// The strict keywords of the messagebox line: quoted, a keyword is a name there.
		bool bStrictKeywords = false;

		// What OpenMW only logs, collected: a stray explicit reference, an invalid operator, ...
		TArray<FNotice> Warnings;
		// "Syntax error" or an incomplete string: the token scanner.cpp stops on.
		bool bError = false;
		FNotice Error;
		int32 Line() const { return LineNumber; }

	private:
		TCHAR Get();
		void Putback();
		TCHAR Peek();
		void Warn(const TCHAR* Cause, int32 Line, const FString& Text = FString());

		FToken MakeToken(const TCHAR* Kind, const FString& Value, const FString& Literal = FString());
		bool ScanName(TCHAR Ch, const FString& Start, bool bTolerant, FToken& OutToken);
		bool ScanQuoted(const FString& Name, FString& OutName);
		bool NameToken(const FString& Name, FToken& OutToken);
		bool ScanNumber(TCHAR Ch, FToken& OutToken);
		bool ScanFloat(const FString& IntPart, FToken& OutToken);
		bool ScanSpecial(TCHAR Ch, FToken& OutToken);
		bool TolerantOr(bool bWasExpectName, TCHAR Ch, const TCHAR* Special, FToken& OutToken);
		bool ScanCompare(TCHAR Ch, bool bLess, FToken& OutToken);
		void Fail(const TCHAR* Cause, int32 Line, const FString& Text);

		FString Text;
		int32 Pos = 0;
		int32 LineNumber = 1;
		int32 Column = 0;
		bool bHasPutback = false;
		FToken PutbackToken;
	};

	// --------------------------------------------------------------------------- the tree

	struct FNode;

	// One branch of an if: the test, the statements, and whether the if was implied by a '('. The
	// "clauses" list of the if node of mwscript.py holds one of these per branch.
	struct FClause
	{
		TSharedPtr<FNode> Test;
		TArray<TSharedPtr<FNode>> Body;
		bool bImplied = false;
	};

	// One node of the tree. Kind is "return", "declare", "set", "if", "while", "messagebox",
	// "instruction", "call", "expr", "int", "float", "string", "id", "discarded", "group", "variable",
	// "member", "binary" or "neg"; the fields below are the fields of the matching dict of mwscript.py,
	// and one a kind does not use keeps its empty value.
	struct FNode
	{
		FString Kind;
		// The line the node started on; the string, id and discarded arguments of OpenMW have none.
		int32 Line = 0;
		bool bHasLine = false;

		// declare: "short", "long" or "float". call: the return type of extensions0.cpp.
		FString Type;
		// variable: the name. instruction and call: the keyword. binary: the operator.
		FString Name;
		// member: the id the member is read from. instruction, call and group: the explicit reference.
		FString Id;
		// member: the member itself.
		FString Member;
		// messagebox: the message.
		FString Message;
		// string, id and discarded: the argument as the scanner read it.
		FString Text;
		// The "if (" line that was written without the if (ScriptParser).
		bool bImplied = false;
		// int: IntValue; float: NumberValue.
		bool bIsInt = false;
		int64 IntValue = 0;
		double NumberValue = 0.0;

		// The children, named as they are in the Python node.
		TSharedPtr<FNode> Target;	// set
		TSharedPtr<FNode> Value;	// set
		TSharedPtr<FNode> Test;		// while
		TSharedPtr<FNode> Expr;		// expr, group, neg
		TSharedPtr<FNode> Left;		// binary
		TSharedPtr<FNode> Right;	// binary
		TArray<TSharedPtr<FNode>> Args;	// instruction, call
		TArray<TSharedPtr<FNode>> Body;	// while
		// if: its branches - the if and every elseif - and the statements of its else, null when there is
		// no else.
		TArray<FClause> Clauses;
		TSharedPtr<TArray<TSharedPtr<FNode>>> Else;
		// messagebox: the buttons, in the order the line wrote them.
		TArray<FString> Buttons;
		/* Portion 4: the lower-cased explicit reference of this node, kept the first time a frame asks for it.
		   The tree of a script is parsed once and run every frame, and `id->Enable` names the same reference every
		   time, so the name is lower-cased once instead of once per frame. */
		mutable FString LowerId;
	};

	// --------------------------------------------------------------------------- the context

	/* What the parser knows about the names outside the script: the ids and the globals of the file
	   (components/compiler/context.hpp). Without them - the way mwscript.py reads a result script, where
	   Context() has neither - every name is taken for an id and nothing is a global, which is what keeps
	   "Unexpected name" and "Unknown variable" quiet. */
	struct FContext
	{
		// The lower-cased ids of the file; bIdsKnown is false when the caller has no id table.
		TSet<FString> Ids;
		bool bIdsKnown = false;
		// The lower-cased GLOB names of the file.
		TSet<FString> Globals;
		bool bGlobalsKnown = false;

		bool IsId(const FString& Name) const { return !bIdsKnown || Ids.Contains(Name.ToLower()); }
		bool IsGlobal(const FString& Name) const { return bGlobalsKnown && Globals.Contains(Name.ToLower()); }
	};

	// --------------------------------------------------------------------------- the result

	struct FParseResult
	{
		FString Name;
		// The locals the script declares, in the order it declares them, after the ones it was given.
		TArray<FString> Locals;
		TArray<TSharedPtr<FNode>> Body;
		TArray<FNotice> Errors;
		TArray<FNotice> Warnings;
		// Every function and instruction name the script used, in the order of the tree.
		TArray<FString> Functions;

		bool Ok() const { return Errors.IsEmpty(); }
	};

	// --------------------------------------------------------------------------- the parse

	/* Parse one script source. bEnd=false is a script with no "End" at the end, which is what a dialogue
	   result script is (DialogueManager::compile). `Locals` are the locals of the script of the actor the
	   player is talking to, which is what DialogueManager::compile hands to the parser of a result script;
	   the key is the name, the value 's', 'l' or 'f'. */
	FParseResult Parse(const FString& Source, const FString& Name = FString(),
					   const FContext& Context = FContext(), bool bEnd = true,
					   const TMap<FString, TCHAR>* Locals = nullptr);

	// --------------------------------------------------------------------------- the dump

	/* The tree as canonical text: one line per node, the children of a node indented by two more spaces
	   and labelled with the field of their parent they came from. dump_tree of mwscript.py writes the same
	   text, so the two parsers can be compared over every script of an ESM. An empty body gives the empty
	   string. */
	FString DumpTree(const TArray<TSharedPtr<FNode>>& Body);

	// The same text for the body of a result.
	FString DumpTree(const FParseResult& Result);

	/* A float as the shortest text that reads back as the same double, which is what Python's repr of a float
	   is. The dump of the tree and the action log of the runner (World/MwScriptRunner.cpp) both write
	   numbers this way, so one place is enough. The exponent is written without leading zeros, because C's
	   printf writes 1e+030 where Python writes 1e+30, and an integral float keeps its ".0", which Python's
	   repr always has. */
	FString FormatFloat(double Value);
}
