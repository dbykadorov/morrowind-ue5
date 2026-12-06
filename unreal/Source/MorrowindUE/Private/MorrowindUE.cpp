// Copyright (c) Morrowind UE5 Contributors. See LICENSE.

#include "MorrowindUE.h"
#include "MwLog.h"
#include "IImageWrapperModule.h"
#include "Modules/ModuleManager.h"

DEFINE_LOG_CATEGORY(LogMw);

void FMorrowindUEModule::StartupModule()
{
	// Loaded here on the game thread: PNG decoding later runs on worker threads.
	FModuleManager::Get().LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
}

void FMorrowindUEModule::ShutdownModule()
{
}

// A monolithic game does not link without a primary game module.
IMPLEMENT_PRIMARY_GAME_MODULE(FMorrowindUEModule, MorrowindUE, "MorrowindUE");
