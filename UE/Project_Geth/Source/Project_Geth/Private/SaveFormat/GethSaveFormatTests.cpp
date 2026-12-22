// Copyright (c) 2026 Ætherknot. SPDX-License-Identifier: MIT
// UE automation tests for the MEA save codec.
//
// Run with:
//   UnrealEditor-CMD.exe <project>.uproject -ExecCmds="Automation RunTests ProjectGeth.SaveFormat"
//
// The directory-sweep test needs real MEA saves. Point GETH_SAVE_DIR at them,
// or leave it unset to use the default Documents location. Without saves the
// sweep test reports itself skipped rather than failed, so a clean checkout
// still builds and runs green.

#include "SaveFormat/GethSaveCodec.h"

#include "Misc/AutomationTest.h"
#include "HAL/PlatformProcess.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	FString SaveDirOrDefault()
	{
		return geth::FindDefaultSaveDirectory();
	}
}

/** CRC and container framing on a single known-good save. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGethSaveFormatContainerTest,
	"ProjectGeth.SaveFormat.ContainerFraming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FGethSaveFormatContainerTest::RunTest(const FString& Parameters)
{
	const FString Dir = SaveDirOrDefault();
	if (Dir.IsEmpty())
	{
		AddWarning(TEXT("No MEA save directory found; set GETH_SAVE_DIR to run this test."));
		return true;
	}

	// Find any Career save to exercise the container path.
	TArray<FString> Candidates;
	IFileManager::Get().FindFiles(Candidates, *(Dir / TEXT("Career*")), true, false);
	if (Candidates.IsEmpty())
	{
		AddWarning(TEXT("No Career* saves in the save directory; set GETH_SAVE_DIR to run this test."));
		return true;
	}

	const FString Target = Dir / Candidates[0];
	const geth::FRoundTripReport Report = geth::RoundTripSaveFile(Target);

	AddInfo(Report.ToString());

	TestTrue(FString::Printf(TEXT("%s should round-trip"), *Candidates[0]), Report.bOk);
	TestTrue(TEXT("container length arithmetic verifies"), Report.Error.IsEmpty());
	TestTrue(TEXT("meta CRC verifies"), Report.bMetaCrcOk);
	TestTrue(TEXT("data CRC verifies"), Report.bDataCrcOk);
	TestEqual(TEXT("re-emitted body is byte-identical"), Report.DiffCount, static_cast<int64>(0));
	TestEqual(TEXT("MEA saves carry 13 agent entries"), Report.AgentCount, 13);

	return true;
}

/** Full sweep: every FBCHUNKS save in the directory must round-trip byte-exact. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FGethSaveFormatSweepTest,
	"ProjectGeth.SaveFormat.DirectorySweep",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FGethSaveFormatSweepTest::RunTest(const FString& Parameters)
{
	const FString Dir = SaveDirOrDefault();
	if (Dir.IsEmpty())
	{
		AddWarning(TEXT("No MEA save directory found; set GETH_SAVE_DIR to run this test."));
		return true;
	}

	const TArray<geth::FRoundTripReport> Reports = geth::RoundTripSaveDirectory(Dir);
	if (Reports.IsEmpty())
	{
		AddWarning(TEXT("No FBCHUNKS saves found in the save directory."));
		return true;
	}

	int32 Failures = 0;
	int32 Ok = 0;
	for (const geth::FRoundTripReport& Report : Reports)
	{
		AddInfo(Report.ToString());
		if (Report.bOk)
		{
			++Ok;
		}
		else
		{
			++Failures;
		}
	}

	TestEqual(TEXT("every FBCHUNKS save round-trips byte-exactly"), Failures, 0);
	TestTrue(TEXT("the sweep found at least one save"), Ok > 0);

	return true;
}