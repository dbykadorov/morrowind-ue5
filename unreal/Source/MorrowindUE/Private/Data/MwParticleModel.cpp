#include "Data/MwParticleModel.h"

#include "Data/MwNif.h"

void MwParticleSystemLook(const FMwNif& Nif, int32 Node, FMwParticleModelSystem& Out)
{
	const TArray<int32> Chain = MwParticleNodeChain(Nif, Node);
	Out.NodeToRoot = MwParticleNodeToRoot(Nif, Chain);

	// The properties of the geometry are inherited down the scene graph as in OpenMW (nifloader.cpp), the nearest
	// one wins: the chain from the root to the node, then its particle geometry.
	TArray<int32> Holders = Chain;
	if (Nif.Blocks.IsValidIndex(Node))
	{
		for (const int32 Child : Nif.Blocks[Node].Children)
		{
			if (Nif.Blocks.IsValidIndex(Child) && (Nif.Blocks[Child].Type == TEXT("NiAutoNormalParticles")
				|| Nif.Blocks[Child].Type == TEXT("NiRotatingParticles")))
			{
				Holders.Add(Child);
			}
		}
	}

	for (const int32 Holder : Holders)
	{
		if (!Nif.Blocks.IsValidIndex(Holder))
		{
			continue;
		}
		for (const int32 Property : Nif.Blocks[Holder].Properties)
		{
			if (!Nif.Blocks.IsValidIndex(Property))
			{
				continue;
			}
			const FMwNifBlock& Prop = Nif.Blocks[Property];
			if (Prop.Type == TEXT("NiAlphaProperty"))
			{
				Out.AlphaFlags = Prop.Flags;
			}
			else if (Prop.Type == TEXT("NiTexturingProperty") && Nif.Blocks.IsValidIndex(Prop.BaseTexture))
			{
				Out.Texture = Nif.Blocks[Prop.BaseTexture].FileName;
			}
			else if (Prop.Type == TEXT("NiMaterialProperty"))
			{
				Out.Diffuse = Prop.MaterialDiffuse;
				Out.Emissive = Prop.MaterialEmissive;
				Out.MaterialAlpha = Prop.MaterialAlpha;
			}
		}
	}
}

TSharedPtr<const FMwParticleModel> MwBuildParticleModel(const FMwNif& Nif)
{
	const TArray<int32> Nodes = MwFindParticleSystems(Nif);
	if (Nodes.IsEmpty())
	{
		return nullptr;
	}
	TSharedPtr<FMwParticleModel> Model = MakeShared<FMwParticleModel>();
	FString Error;
	for (const int32 Node : Nodes)
	{
		FMwParticleSim Sim;
		if (!Sim.Build(Nif, Node, Error))
		{
			// A system the file describes badly is skipped, as BuildFromNif skips it.
			continue;
		}
		FMwParticleModelSystem System;
		System.Proto = MoveTemp(Sim);
		MwParticleSystemLook(Nif, Node, System);
		Model->Systems.Add(MoveTemp(System));
	}
	return Model->Systems.Num() > 0 ? Model : nullptr;
}
