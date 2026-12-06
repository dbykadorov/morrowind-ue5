#include "Data/MwAnim.h"

// The rule of every function here is OpenMW 0.48's, file by file: components/nif/base.hpp (the extrapolation
// flags), components/nif/nifkey.hpp (the keys), components/nifosg/controller.hpp (ControllerFunction and the
// ValueInterpolator), nifosg/controller.cpp (KeyframeController), nifloader.cpp:169 (the text keys) and
// mwrender/animation.cpp:863 (the groups). The math is done in double, as OSG does, on the floats of the file.

namespace MwAnim
{
	namespace
	{
		// The keys around Time, as interpKey picks them: the same index twice at or before the first key and at
		// or after the last one, otherwise the key before and the key at or after Time.
		bool KeysAround(TConstArrayView<float> Times, float Time, int32& Low, int32& High)
		{
			const int32 Num = Times.Num();
			if (!Num)
			{
				return false;
			}
			if (Time <= Times[0])
			{
				Low = High = 0;
				return true;
			}
			if (Time >= Times[Num - 1])
			{
				Low = High = Num - 1;
				return true;
			}
			int32 A = 0, B = Num - 1; // lower_bound(Time)
			while (B - A > 1)
			{
				const int32 M = (A + B) / 2;
				if (Times[M] >= Time)
				{
					B = M;
				}
				else
				{
					A = M;
				}
			}
			Low = A;
			High = B;
			return true;
		}

		double Fraction(TConstArrayView<float> Times, int32 Low, int32 High, float Time)
		{
			const double Span = double(Times[High]) - double(Times[Low]);
			return Span != 0.0 ? (double(Time) - double(Times[Low])) / Span : 0.0;
		}

		// osg::Quat::slerp(t, a, b): the short way round, the linear path when the two are very close, and the
		// result normalised.
		FQuat4f Slerp(double T, const FQuat4f& A, const FQuat4f& B)
		{
			double Ax = A.X, Ay = A.Y, Az = A.Z, Aw = A.W;
			double Bx = B.X, By = B.Y, Bz = B.Z, Bw = B.W;
			double CosOmega = Ax * Bx + Ay * By + Az * Bz + Aw * Bw;
			if (CosOmega < 0.0)
			{
				CosOmega = -CosOmega;
				Bx = -Bx;
				By = -By;
				Bz = -Bz;
				Bw = -Bw;
			}
			double Scale0, Scale1;
			if (CosOmega > 0.9995)
			{
				Scale0 = 1.0 - T;
				Scale1 = T;
			}
			else
			{
				const double Omega = FMath::Acos(CosOmega);
				const double SinOmega = FMath::Sin(Omega);
				Scale0 = FMath::Sin((1.0 - T) * Omega) / SinOmega;
				Scale1 = FMath::Sin(T * Omega) / SinOmega;
			}
			FQuat4f Result(static_cast<float>(Scale0 * Ax + Scale1 * Bx),
			               static_cast<float>(Scale0 * Ay + Scale1 * By),
			               static_cast<float>(Scale0 * Az + Scale1 * Bz),
			               static_cast<float>(Scale0 * Aw + Scale1 * Bw));
			Result.Normalize();
			return Result;
		}

		// interpolate() of a quaternion channel: constant steps at the half, everything else slerps (OpenMW 0.48
		// has no quadratic and no TCB interpolation for quaternions).
		FQuat4f InterpolateRotation(const FMwNifRotationKeys& Keys, int32 Low, int32 High, double F)
		{
			if (Keys.Type == 5)
			{
				return F > 0.5 ? Keys.Values[High] : Keys.Values[Low];
			}
			return Slerp(F, Keys.Values[Low], Keys.Values[High]);
		}

		// interpolate() of a float or a position channel.
		FVector4f InterpolateValues(int32 KeyType, const FVector4f& A, const FVector4f& B,
		                            const FVector4f& AOutTangent, const FVector4f& BInTangent, double F, int32 Width)
		{
			FVector4f Out = A;
			if (KeyType == 5) // constant
			{
				return F > 0.5 ? B : A;
			}
			if (KeyType == 2) // quadratic: a cubic Hermite with the tangents of the file
			{
				const double T = F;
				const double T2 = T * T;
				const double T3 = T2 * T;
				const double B1 = 2.0 * T3 - 3.0 * T2 + 1.0;
				const double B2 = -2.0 * T3 + 3.0 * T2;
				const double B3 = T3 - 2.0 * T2 + T;
				const double B4 = T3 - T2;
				for (int32 C = 0; C < Width; ++C)
				{
					Out[C] = static_cast<float>(A[C] * B1 + B[C] * B2 + AOutTangent[C] * B3 + BInTangent[C] * B4);
				}
				return Out;
			}
			for (int32 C = 0; C < Width; ++C) // linear, TCB and XYZ: the lerp OpenMW falls back to
			{
				Out[C] = static_cast<float>(A[C] + (B[C] - A[C]) * F);
			}
			return Out;
		}

		FVector4f As4(const FVector3f& V)
		{
			return FVector4f(V.X, V.Y, V.Z, 0.f);
		}

		FVector3f As3(const FVector4f& V)
		{
			return FVector3f(V.X, V.Y, V.Z);
		}

		// osg::Quat(angle, axis) and Quat::makeRotate: (sin(angle/2) * axis, cos(angle/2)), normalised.
		FQuat4f FromAngleAxis(double Angle, double X, double Y, double Z)
		{
			const double S = FMath::Sin(Angle * 0.5);
			FQuat4f Q(static_cast<float>(S * X), static_cast<float>(S * Y), static_cast<float>(S * Z),
			          static_cast<float>(FMath::Cos(Angle * 0.5)));
			Q.Normalize();
			return Q;
		}
	}

	float MwAnimControllerTime(const FMwNifTimeController& Controller, float Value)
	{
		const double Time = double(Controller.Frequency) * double(Value) + double(Controller.Phase);
		const double Start = Controller.StartTime, Stop = Controller.StopTime;
		if (Time >= Start && Time <= Stop)
		{
			return static_cast<float>(Time);
		}
		switch (Controller.Flags & 6) // components/nif/base.hpp: ExtrapolationMode
		{
		case 0: // cycle
		{
			const double Delta = Stop - Start;
			if (Delta <= 0.0)
			{
				return Controller.StartTime;
			}
			const double Cycles = (Time - Start) / Delta;
			return static_cast<float>(Start + (Cycles - FMath::FloorToDouble(Cycles)) * Delta);
		}
		case 2: // reverse
		{
			const double Delta = Stop - Start;
			if (Delta <= 0.0)
			{
				return Controller.StartTime;
			}
			const double Cycles = (Time - Start) / Delta;
			const double Remainder = (Cycles - FMath::FloorToDouble(Cycles)) * Delta;
			const int32 Whole = FMath::TruncToInt(FMath::Abs(FMath::FloorToDouble(Cycles)));
			return static_cast<float>((Whole % 2) == 0 ? Start + Remainder : Stop - Remainder);
		}
		default: // constant, and what an unknown mode does too
			return static_cast<float>(FMath::Clamp(Time, Start, Stop));
		}
	}

	bool MwAnimInterpFloatKeys(const FMwNifFloatKeys& Keys, float Time, float& OutValue)
	{
		int32 Low = 0, High = 0;
		if (!KeysAround(Keys.Times, Time, Low, High))
		{
			return false;
		}
		if (Low == High)
		{
			OutValue = Keys.Values[Low];
			return true;
		}
		const FVector4f A(Keys.Values[Low], 0.f, 0.f, 0.f);
		const FVector4f B(Keys.Values[High], 0.f, 0.f, 0.f);
		const FVector4f AOut = Keys.OutTangents.Num() ? FVector4f(Keys.OutTangents[Low], 0.f, 0.f, 0.f) : FVector4f(0.f, 0.f, 0.f, 0.f);
		const FVector4f BIn = Keys.InTangents.Num() ? FVector4f(Keys.InTangents[High], 0.f, 0.f, 0.f) : FVector4f(0.f, 0.f, 0.f, 0.f);
		OutValue = InterpolateValues(Keys.Type, A, B, AOut, BIn, Fraction(Keys.Times, Low, High, Time), 1).X;
		return true;
	}

	bool MwAnimInterpVectorKeys(const FMwNifVectorKeys& Keys, float Time, FVector3f& OutValue)
	{
		int32 Low = 0, High = 0;
		if (!KeysAround(Keys.Times, Time, Low, High))
		{
			return false;
		}
		if (Low == High)
		{
			OutValue = Keys.Values[Low];
			return true;
		}
		const bool bTangents = Keys.InTangents.Num() == Keys.Values.Num() && Keys.OutTangents.Num() == Keys.Values.Num();
		const FVector4f A = As4(Keys.Values[Low]);
		const FVector4f B = As4(Keys.Values[High]);
		const FVector4f AOut = bTangents ? As4(Keys.OutTangents[Low]) : FVector4f(0.f, 0.f, 0.f, 0.f);
		const FVector4f BIn = bTangents ? As4(Keys.InTangents[High]) : FVector4f(0.f, 0.f, 0.f, 0.f);
		OutValue = As3(InterpolateValues(Keys.Type, A, B, AOut, BIn, Fraction(Keys.Times, Low, High, Time), 3));
		return true;
	}

	bool MwAnimInterpRotationKeys(const FMwNifRotationKeys& Keys, float Time, FQuat4f& OutValue)
	{
		int32 Low = 0, High = 0;
		if (!KeysAround(Keys.Times, Time, Low, High))
		{
			return false;
		}
		if (Low == High)
		{
			OutValue = Keys.Values[Low];
			return true;
		}
		OutValue = InterpolateRotation(Keys, Low, High, Fraction(Keys.Times, Low, High, Time));
		return true;
	}

	FQuat4f MwAnimXyzRotation(const FMwNifRotationKeys& Keys, float Time)
	{
		// getXYZRotation: a track without keys turns nothing, and the three are multiplied in the file's order.
		float XAngle = 0.f, YAngle = 0.f, ZAngle = 0.f;
		MwAnimInterpFloatKeys(Keys.X, Time, XAngle);
		MwAnimInterpFloatKeys(Keys.Y, Time, YAngle);
		MwAnimInterpFloatKeys(Keys.Z, Time, ZAngle);
		const FQuat4f Xr = FromAngleAxis(XAngle, 1.0, 0.0, 0.0);
		const FQuat4f Yr = FromAngleAxis(YAngle, 0.0, 1.0, 0.0);
		const FQuat4f Zr = FromAngleAxis(ZAngle, 0.0, 0.0, 1.0);
		static const TCHAR* Orders[] = {TEXT("XYZ"), TEXT("XZY"), TEXT("YZX"), TEXT("YXZ"), TEXT("ZXY"),
			TEXT("ZYX"), TEXT("XYX"), TEXT("YZY"), TEXT("ZXZ")};
		const TCHAR* Order = Orders[FMath::Clamp(Keys.AxisOrder, 0, static_cast<int32>(UE_ARRAY_COUNT(Orders)) - 1)];
		FQuat4f Result = FQuat4f::Identity;
		for (const TCHAR* Axis = Order; *Axis; ++Axis)
		{
			switch (*Axis)
			{
			case TEXT('X'): Result = Result * Xr; break;
			case TEXT('Y'): Result = Result * Yr; break;
			case TEXT('Z'): Result = Result * Zr; break;
			default: break;
			}
		}
		return Result;
	}

	FPose MwAnimBonePose(const FMwNifBlock& Controller, const FMwNifBlock& Data, float Value)
	{
		FPose Pose;
		Pose.Time = MwAnimControllerTime(Controller.TimeController, Value);
		if (MwAnimInterpRotationKeys(Data.RotationKeys, Pose.Time, Pose.Rotation))
		{
			Pose.Channels |= RotationChannel;
		}
		else if (Data.RotationKeys.X.Times.Num() || Data.RotationKeys.Y.Times.Num() || Data.RotationKeys.Z.Times.Num())
		{
			Pose.Rotation = MwAnimXyzRotation(Data.RotationKeys, Pose.Time);
			Pose.Channels |= RotationChannel;
		}
		if (MwAnimInterpVectorKeys(Data.TranslationKeys, Pose.Time, Pose.Translation))
		{
			Pose.Channels |= TranslationChannel;
		}
		float Scale = 1.f;
		if (MwAnimInterpFloatKeys(Data.ScaleKeys, Pose.Time, Scale))
		{
			Pose.Scale = Scale;
			Pose.Channels |= ScaleChannel;
		}
		return Pose;
	}

	void MwAnimTextKeys(const FMwNif& Nif, TArray<TPair<float, FString>>& Out)
	{
		for (const FMwNifBlock& Block : Nif.Blocks)
		{
			if (Block.Type != TEXT("NiTextKeyExtraData"))
			{
				continue;
			}
			for (const TPair<float, FString>& Key : Block.TextKeys)
			{
				// extractTextKeys: one key can hold several lines; they are trimmed and lower cased.
				TArray<FString> Lines;
				Key.Value.ParseIntoArrayLines(Lines, false);
				for (const FString& Line : Lines)
				{
					const FString Trimmed = Line.TrimStartAndEnd();
					if (!Trimmed.IsEmpty())
					{
						Out.Emplace(Key.Key, Trimmed.ToLower());
					}
				}
			}
		}
		// The text keys of OpenMW's TextKeyMap are ordered by time.
		Out.StableSort([](const TPair<float, FString>& A, const TPair<float, FString>& B) { return A.Key < B.Key; });
	}

	void MwAnimGroups(const TArray<TPair<float, FString>>& Keys, TMap<FString, FGroup>& Out)
	{
		TArray<FString> Names;
		for (const TPair<float, FString>& Key : Keys)
		{
			// TextKeyMap::emplace: the group is the text before the first ": ".
			const int32 Separator = Key.Value.Find(TEXT(": "));
			if (Separator > 0)
			{
				const FString Name = Key.Value.Left(Separator);
				if (!Names.Contains(Name))
				{
					Names.Add(Name);
				}
			}
		}
		for (const FString& Name : Names)
		{
			// The last of each tag wins, as the reverse search of reset and of calcAnimVelocity does.
			float Start = 0.f, Stop = 0.f, LoopStart = 0.f, LoopStop = 0.f;
			bool bStart = false, bStop = false, bLoopStart = false, bLoopStop = false;
			for (const TPair<float, FString>& Key : Keys)
			{
				if (Key.Value == Name + TEXT(": start"))
				{
					Start = Key.Key;
					bStart = true;
				}
				else if (Key.Value.StartsWith(Name + TEXT(": stop"))) // "Idle3: Stop." of the Scrib counts too
				{
					Stop = Key.Key;
					bStop = true;
				}
				else if (Key.Value == Name + TEXT(": loop start"))
				{
					LoopStart = Key.Key;
					bLoopStart = true;
				}
				else if (Key.Value == Name + TEXT(": loop stop"))
				{
					LoopStop = Key.Key;
					bLoopStop = true;
				}
			}
			if (!bStart || !bStop || Start > Stop)
			{
				continue;
			}
			FGroup Group;
			Group.Start = Start;
			Group.Stop = Stop;
			Group.LoopStart = bLoopStart ? LoopStart : Start;
			Group.LoopStop = bLoopStop ? LoopStop : Stop;
			Out.Add(Name, Group);
		}
	}

	void MwAnimBones(const FMwNif& Nif, TArray<FBone>& Out)
	{
		for (const int32 Root : Nif.Roots)
		{
			if (!Nif.Blocks.IsValidIndex(Root))
			{
				continue;
			}
			// loadKf: the extra data chain of the NiSequenceStreamHelper and its controller chain, paired from
			// the second extra data on (the first one holds the text keys).
			TArray<int32> Extras, Controllers;
			for (int32 Link = Nif.Blocks[Root].ExtraData; Link >= 0 && Nif.Blocks.IsValidIndex(Link);)
			{
				Extras.Add(Link);
				Link = Nif.Blocks[Link].ExtraData;
			}
			for (int32 Link = Nif.Blocks[Root].Controller; Link >= 0 && Nif.Blocks.IsValidIndex(Link);)
			{
				Controllers.Add(Link);
				Link = Nif.Blocks[Link].TimeController.Next;
			}
			const int32 Num = FMath::Min(Extras.Num() - 1, Controllers.Num());
			for (int32 I = 0; I < Num; ++I)
			{
				const FMwNifBlock& Extra = Nif.Blocks[Extras[I + 1]];
				const FMwNifBlock& Ctrl = Nif.Blocks[Controllers[I]];
				if (Extra.Type != TEXT("NiStringExtraData") || Ctrl.Type != TEXT("NiKeyframeController") ||
					Ctrl.ControllerData < 0)
				{
					continue;
				}
				FBone Bone;
				Bone.Name = Extra.Name; // NiStringExtraData keeps its string as the block's name
				Bone.Controller = Controllers[I];
				Bone.Data = Ctrl.ControllerData;
				Out.Add(Bone);
			}
		}
	}
}
