#pragma once

#include "CoreMinimal.h"
#include "Data/MwImage.h"

// Builds a tangent space normal map from the top mip of a colour texture (runtime step 33). Out gets BGRA mips down to 1x1:
// B = X, G = Y, R = Z, each as round((v * 0.5 + 0.5) * 255), A = 255. The Y axis is the DirectX one: +Y points to the top
// row (row 0).
// False only when Top is empty or its Bgra size is not Width * Height * 4; Out is written only on success.
bool MwBuildNormalMap(const FMwImageMip& Top, float Strength, FMwImage& Out);
