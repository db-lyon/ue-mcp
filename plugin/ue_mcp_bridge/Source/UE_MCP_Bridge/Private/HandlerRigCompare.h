#pragma once

// Rig comparison shared by animation(compare_rigs) (#2190) and
// asset(fit_rigged_mesh_to_skeleton) (#2191). A rig is a reference skeleton in
// component space plus, when a mesh is known, the bounds of its skin. From that
// it reads the height, the up and forward axes and the root scale, and it
// compares two rigs bone by bone after turning, scaling and placing one onto the
// other.
//
// Axes are read from the bones, never assumed: up runs from the feet to the
// head, and forward is up crossed with the left-minus-right offset of the
// mirrored bones (upperarm_l and upperarm_r, LeftArm and RightArm), which holds
// in Unreal's left-handed frame for a character facing any direction.

#include "CoreMinimal.h"
#include "HandlerUtils.h"

#include "Animation/Skeleton.h"
#include "Engine/SkeletalMesh.h"
#include "ReferenceSkeleton.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"

namespace MCPRigCompare
{
	/** Height ratio beyond which two rigs count as different sizes. */
	constexpr double HeightRatioTolerance = 0.02;
	/** Share of the smaller rig's bones that must be shared by name for a fit rather than a retarget. */
	constexpr double SharedNameRatio = 0.6;

	struct FRig
	{
		FString Source;
		FString Kind;
		TArray<FName> Names;
		TArray<int32> Parents;
		TArray<TArray<int32>> Children;
		TArray<FTransform> Local;
		TArray<FTransform> Component;
		TMap<FName, int32> Index;

		bool bHasMeshBox = false;
		FBox MeshBox = FBox(ForceInit);

		/** Unit axes snapped to the nearest of +-X, +-Y, +-Z, and the vectors they were read from. */
		FVector Up = FVector::UpVector;
		FVector Forward = FVector::RightVector;
		FVector UpRaw = FVector::UpVector;
		FVector ForwardRaw = FVector::RightVector;
		FString UpSource;
		FString ForwardSource;

		double Height = 0.0;
		FString HeightSource;
		/** Ground point under the pelvis, where two rigs are placed onto each other. */
		FVector Anchor = FVector::ZeroVector;

		int32 Num() const { return Names.Num(); }
		int32 Find(const FName Name) const
		{
			const int32* Found = Index.Find(Name);
			return Found ? *Found : INDEX_NONE;
		}
		FVector Joint(int32 Bone) const { return Component[Bone].GetLocation(); }
	};

	inline FString AxisName(const FVector& Axis)
	{
		const FVector A = Axis.GetAbs();
		if (A.X >= A.Y && A.X >= A.Z) return Axis.X >= 0.0 ? TEXT("+X") : TEXT("-X");
		if (A.Y >= A.Z) return Axis.Y >= 0.0 ? TEXT("+Y") : TEXT("-Y");
		return Axis.Z >= 0.0 ? TEXT("+Z") : TEXT("-Z");
	}

	/** The signed unit axis nearest V. */
	inline FVector SnapAxis(const FVector& V)
	{
		const FVector A = V.GetAbs();
		if (A.X >= A.Y && A.X >= A.Z) return FVector(V.X >= 0.0 ? 1.0 : -1.0, 0.0, 0.0);
		if (A.Y >= A.Z) return FVector(0.0, V.Y >= 0.0 ? 1.0 : -1.0, 0.0);
		return FVector(0.0, 0.0, V.Z >= 0.0 ? 1.0 : -1.0);
	}

	/** Angle of a rotation in degrees, 0 to 180. */
	inline double AngleDegrees(const FQuat& Q)
	{
		const FQuat N = Q.GetNormalized();
		return FMath::RadiansToDegrees(2.0 * FMath::Acos(FMath::Clamp(FMath::Abs(N.W), 0.0, 1.0)));
	}

	/**
	 * The mirrored name of a sided bone and which side it is on: +1 left, -1 right,
	 * 0 when the name carries no side. Covers _l/_r and .l/.r suffixes, l_/r_
	 * prefixes and Left/Right anywhere in the name.
	 */
	inline int32 MirrorName(const FString& Name, FString& OutOther)
	{
		const FString Lower = Name.ToLower();
		const FString Base = Lower.LeftChop(2);
		if (Lower.EndsWith(TEXT("_l"))) { OutOther = Base + TEXT("_r"); return 1; }
		if (Lower.EndsWith(TEXT("_r"))) { OutOther = Base + TEXT("_l"); return -1; }
		if (Lower.EndsWith(TEXT(".l"))) { OutOther = Base + TEXT(".r"); return 1; }
		if (Lower.EndsWith(TEXT(".r"))) { OutOther = Base + TEXT(".l"); return -1; }
		if (Lower.StartsWith(TEXT("l_"))) { OutOther = TEXT("r_") + Lower.RightChop(2); return 1; }
		if (Lower.StartsWith(TEXT("r_"))) { OutOther = TEXT("l_") + Lower.RightChop(2); return -1; }
		if (Lower.Contains(TEXT("left"))) { OutOther = Lower.Replace(TEXT("left"), TEXT("right")); return 1; }
		if (Lower.Contains(TEXT("right"))) { OutOther = Lower.Replace(TEXT("right"), TEXT("left")); return -1; }
		return 0;
	}

	inline bool NameHas(const FName Name, const TCHAR* Part)
	{
		return Name.ToString().ToLower().Contains(Part);
	}

	/** The pelvis or hips bone, preferring an exact name, else INDEX_NONE. */
	inline int32 FindPelvis(const FRig& Rig)
	{
		for (const TCHAR* Exact : { TEXT("pelvis"), TEXT("hips") })
		{
			const int32 Found = Rig.Find(FName(Exact));
			if (Found != INDEX_NONE) return Found;
		}
		for (int32 Bone = 0; Bone < Rig.Num(); ++Bone)
		{
			if (NameHas(Rig.Names[Bone], TEXT("pelvis")) || NameHas(Rig.Names[Bone], TEXT("hips"))) return Bone;
		}
		return INDEX_NONE;
	}

	/** Mean joint of the bones whose names contain Part and none of the parts in Not. */
	inline bool MeanJoint(const FRig& Rig, const TCHAR* Part, std::initializer_list<const TCHAR*> Not, FVector& Out)
	{
		FVector Sum = FVector::ZeroVector;
		int32 Count = 0;
		for (int32 Bone = 0; Bone < Rig.Num(); ++Bone)
		{
			if (!NameHas(Rig.Names[Bone], Part)) continue;
			bool bSkip = false;
			for (const TCHAR* Excluded : Not) bSkip |= NameHas(Rig.Names[Bone], Excluded);
			if (bSkip) continue;
			Sum += Rig.Joint(Bone);
			++Count;
		}
		if (Count == 0) return false;
		Out = Sum / Count;
		return true;
	}

	/** Reads the up and forward axes, the height and the anchor from the bones and the mesh bounds. */
	inline void Analyze(FRig& Rig)
	{
		if (Rig.Num() == 0) return;

		// Up: from the feet to the head.
		FVector Head, Feet;
		const bool bHead = MeanJoint(Rig, TEXT("head"), { TEXT("ik_"), TEXT("end"), TEXT("top") }, Head)
			|| MeanJoint(Rig, TEXT("head"), {}, Head);
		const bool bFeet = MeanJoint(Rig, TEXT("foot"), { TEXT("ik_") }, Feet) || MeanJoint(Rig, TEXT("ankle"), {}, Feet);
		Rig.UpSource = TEXT("assumed");
		Rig.UpRaw = FVector::UpVector;
		if (bHead && bFeet && !(Head - Feet).IsNearlyZero(1.0e-3))
		{
			Rig.UpRaw = (Head - Feet).GetSafeNormal();
			Rig.UpSource = TEXT("feetToHead");
		}
		else if (bHead && !(Head - Rig.Joint(0)).IsNearlyZero(1.0e-3))
		{
			Rig.UpRaw = (Head - Rig.Joint(0)).GetSafeNormal();
			Rig.UpSource = TEXT("rootToHead");
		}
		Rig.Up = SnapAxis(Rig.UpRaw);

		// Forward: up crossed with the left-minus-right offset of mirrored bones.
		FVector Lateral = FVector::ZeroVector;
		for (int32 Bone = 0; Bone < Rig.Num(); ++Bone)
		{
			FString Other;
			if (MirrorName(Rig.Names[Bone].ToString(), Other) != 1) continue;
			const int32 Mirror = Rig.Find(FName(*Other));
			if (Mirror != INDEX_NONE) Lateral += Rig.Joint(Bone) - Rig.Joint(Mirror);
		}
		Lateral -= FVector::DotProduct(Lateral, Rig.Up) * Rig.Up;
		Rig.ForwardSource = TEXT("assumed");
		FVector ForwardRaw = FVector::ZeroVector;
		if (!Lateral.IsNearlyZero(1.0e-3))
		{
			ForwardRaw = FVector::CrossProduct(Rig.Up, Lateral.GetSafeNormal());
			Rig.ForwardSource = TEXT("leftRightBones");
		}
		else
		{
			FVector Toes;
			if (bFeet && (MeanJoint(Rig, TEXT("toe"), { TEXT("ik_") }, Toes) || MeanJoint(Rig, TEXT("ball"), { TEXT("ik_") }, Toes)))
			{
				ForwardRaw = Toes - Feet;
				ForwardRaw -= FVector::DotProduct(ForwardRaw, Rig.Up) * Rig.Up;
				if (!ForwardRaw.IsNearlyZero(1.0e-3)) Rig.ForwardSource = TEXT("footToToe");
			}
		}
		if (Rig.ForwardSource == TEXT("assumed"))
		{
			// The convention of a skeletal mesh imported into Unreal: facing +Y with Z up.
			ForwardRaw = FMath::Abs(Rig.Up.Y) > 0.5 ? FVector::ForwardVector : FVector::RightVector;
		}
		Rig.ForwardRaw = ForwardRaw.GetSafeNormal();
		FVector Flat = Rig.ForwardRaw - FVector::DotProduct(Rig.ForwardRaw, Rig.Up) * Rig.Up;
		if (Flat.IsNearlyZero(1.0e-6)) Flat = FMath::Abs(Rig.Up.Y) > 0.5 ? FVector::ForwardVector : FVector::RightVector;
		Rig.Forward = SnapAxis(Flat);

		// Height and ground, along up.
		double Low = TNumericLimits<double>::Max();
		double High = TNumericLimits<double>::Lowest();
		if (Rig.bHasMeshBox && Rig.MeshBox.IsValid)
		{
			for (int32 Corner = 0; Corner < 8; ++Corner)
			{
				const FVector P(
					(Corner & 1) ? Rig.MeshBox.Max.X : Rig.MeshBox.Min.X,
					(Corner & 2) ? Rig.MeshBox.Max.Y : Rig.MeshBox.Min.Y,
					(Corner & 4) ? Rig.MeshBox.Max.Z : Rig.MeshBox.Min.Z);
				const double H = FVector::DotProduct(P, Rig.Up);
				Low = FMath::Min(Low, H);
				High = FMath::Max(High, H);
			}
			Rig.HeightSource = TEXT("meshBounds");
		}
		else
		{
			for (int32 Bone = 0; Bone < Rig.Num(); ++Bone)
			{
				const double H = FVector::DotProduct(Rig.Joint(Bone), Rig.Up);
				Low = FMath::Min(Low, H);
				High = FMath::Max(High, H);
			}
			Rig.HeightSource = TEXT("joints");
		}
		Rig.Height = FMath::Max(High - Low, 0.0);

		FVector Centre = FVector::ZeroVector;
		const int32 Pelvis = FindPelvis(Rig);
		if (Pelvis != INDEX_NONE)
		{
			Centre = Rig.Joint(Pelvis);
		}
		else
		{
			for (int32 Bone = 0; Bone < Rig.Num(); ++Bone) Centre += Rig.Joint(Bone);
			Centre /= Rig.Num();
		}
		Rig.Anchor = Centre - FVector::DotProduct(Centre, Rig.Up) * Rig.Up + Low * Rig.Up;
	}

	/** A rig from bone names, parents and local reference poses, parents before children. */
	inline FRig MakeRig(
		const TArray<FName>& Names,
		const TArray<int32>& Parents,
		const TArray<FTransform>& Local,
		const FBox* MeshBox,
		const FString& Source,
		const FString& Kind)
	{
		FRig Rig;
		Rig.Source = Source;
		Rig.Kind = Kind;
		Rig.Names = Names;
		Rig.Parents = Parents;
		Rig.Local = Local;
		Rig.Component.SetNum(Names.Num());
		Rig.Children.SetNum(Names.Num());
		for (int32 Bone = 0; Bone < Names.Num(); ++Bone)
		{
			const int32 Parent = Parents[Bone];
			Rig.Component[Bone] = Parent == INDEX_NONE ? Local[Bone] : Local[Bone] * Rig.Component[Parent];
			if (Parent != INDEX_NONE) Rig.Children[Parent].Add(Bone);
			Rig.Index.Add(Names[Bone], Bone);
		}
		if (MeshBox && MeshBox->IsValid)
		{
			Rig.bHasMeshBox = true;
			Rig.MeshBox = *MeshBox;
		}
		Analyze(Rig);
		return Rig;
	}

	inline FRig MakeRig(const FReferenceSkeleton& Ref, const FBox* MeshBox, const FString& Source, const FString& Kind)
	{
		TArray<FName> Names;
		TArray<int32> Parents;
		for (const FMeshBoneInfo& Info : Ref.GetRawRefBoneInfo())
		{
			Names.Add(Info.Name);
			Parents.Add(Info.ParentIndex);
		}
		return MakeRig(Names, Parents, Ref.GetRawRefBonePose(), MeshBox, Source, Kind);
	}

	/** A SkeletalMesh's reference skeleton and the bounds of its imported skin. */
	inline FRig MakeRig(const USkeletalMesh* Mesh, const FString& Source, const FString& Kind)
	{
		const FBox Box = Mesh->GetImportedBounds().GetBox();
		return MakeRig(Mesh->GetRefSkeleton(), &Box, Source, Kind);
	}

	/** The local axis of a bone that points at its children, or its parent's when it has none. */
	inline FVector PrimaryAxis(const FRig& Rig, int32 Bone)
	{
		for (int32 Walk = Bone; Walk != INDEX_NONE; Walk = Rig.Parents[Walk])
		{
			FVector Direction = FVector::ZeroVector;
			for (const int32 Child : Rig.Children[Walk]) Direction += Rig.Joint(Child) - Rig.Joint(Walk);
			if (Direction.IsNearlyZero(1.0e-4)) continue;
			return SnapAxis(Rig.Component[Bone].GetRotation().UnrotateVector(Direction));
		}
		return FVector::ForwardVector;
	}

	/** Turns, scales and places points and frames of one rig's component space onto another's. */
	struct FAlign
	{
		FQuat Rotation = FQuat::Identity;
		double Scale = 1.0;
		FVector FromAnchor = FVector::ZeroVector;
		FVector ToAnchor = FVector::ZeroVector;

		FVector Point(const FVector& P) const { return Rotation.RotateVector(P - FromAnchor) * Scale + ToAnchor; }
		FQuat Frame(const FQuat& Q) const { return (Rotation * Q).GetNormalized(); }
		FTransform Bone(const FTransform& T) const { return FTransform(Frame(T.GetRotation()), Point(T.GetLocation())); }
	};

	/** The rotation taking one forward/up pair onto another. Both pairs must be orthonormal. */
	inline FQuat AxesRotation(const FVector& FromForward, const FVector& FromUp, const FVector& ToForward, const FVector& ToUp)
	{
		const FMatrix From(FromForward, FromUp, FVector::CrossProduct(FromForward, FromUp), FVector::ZeroVector);
		const FMatrix To(ToForward, ToUp, FVector::CrossProduct(ToForward, ToUp), FVector::ZeroVector);
		return FQuat(From.GetTransposed() * To).GetNormalized();
	}

	/** Puts From onto To: its forward and up onto To's, scaled by Scale about its anchor, anchor on anchor. */
	inline FAlign AlignTo(const FRig& From, const FRig& To, double Scale)
	{
		FAlign Align;
		Align.Rotation = AxesRotation(From.Forward, From.Up, To.Forward, To.Up);
		Align.Scale = Scale;
		Align.FromAnchor = From.Anchor;
		Align.ToAnchor = To.Anchor;
		return Align;
	}

	struct FBoneDiff
	{
		FName Name;
		int32 A = INDEX_NONE;
		int32 B = INDEX_NONE;
		double DistanceCm = 0.0;
		double FrameAngle = 0.0;
		FVector Axis = FVector::ForwardVector;
		double AxisAngle = 0.0;
		double Roll = 0.0;
	};

	struct FComparison
	{
		FAlign Align;
		bool bNormalized = true;
		TArray<FName> OnlyInA;
		TArray<FName> OnlyInB;
		TArray<FBoneDiff> Bones;
		double MaxDistance = 0.0;
		double MeanDistance = 0.0;
		double MaxFrameAngle = 0.0;
		double MeanFrameAngle = 0.0;
		FName WorstDistanceBone;
		FName WorstAngleBone;
		double SharedRatio = 0.0;
		double HeightRatio = 1.0;
		bool bSameUp = true;
		bool bSameForward = true;
		double AngleTolerance = 5.0;
		double DistanceTolerance = 2.0;
		FString Verdict;
		TArray<FString> Reasons;
	};

	/**
	 * Compares B against A bone by bone. With bNormalize, B is first turned so its
	 * forward and up match A's, scaled to A's height and placed on A's anchor; without
	 * it the two are compared where they stand. Distances are in A's centimetres;
	 * frame angles are between A's bone frame and B's turned one, split into how far
	 * A's primary axis swings and how far the frame rolls about it.
	 */
	inline FComparison Compare(const FRig& A, const FRig& B, double AngleTolerance, double DistanceTolerance, bool bNormalize = true)
	{
		FComparison Out;
		Out.bNormalized = bNormalize;
		Out.AngleTolerance = AngleTolerance;
		Out.DistanceTolerance = DistanceTolerance;
		Out.HeightRatio = B.Height > KINDA_SMALL_NUMBER ? A.Height / B.Height : 1.0;
		Out.bSameUp = A.Up.Equals(B.Up, 1.0e-3);
		Out.bSameForward = A.Forward.Equals(B.Forward, 1.0e-3);
		if (bNormalize) Out.Align = AlignTo(B, A, Out.HeightRatio);

		for (int32 Bone = 0; Bone < A.Num(); ++Bone)
		{
			const int32 Other = B.Find(A.Names[Bone]);
			if (Other == INDEX_NONE)
			{
				Out.OnlyInA.Add(A.Names[Bone]);
				continue;
			}
			FBoneDiff Diff;
			Diff.Name = A.Names[Bone];
			Diff.A = Bone;
			Diff.B = Other;
			Diff.DistanceCm = FVector::Dist(A.Joint(Bone), Out.Align.Point(B.Joint(Other)));
			const FQuat FrameA = A.Component[Bone].GetRotation().GetNormalized();
			const FQuat FrameB = Out.Align.Frame(B.Component[Other].GetRotation());
			const FQuat Delta = (FrameA.Inverse() * FrameB).GetNormalized();
			Diff.FrameAngle = AngleDegrees(Delta);
			Diff.Axis = PrimaryAxis(A, Bone);
			FQuat Swing, Twist;
			Delta.ToSwingTwist(Diff.Axis, Swing, Twist);
			Diff.AxisAngle = AngleDegrees(Swing);
			Diff.Roll = FRotator::NormalizeAxis(FMath::RadiansToDegrees(Twist.GetTwistAngle(Diff.Axis)));
			Out.Bones.Add(Diff);
		}
		for (int32 Bone = 0; Bone < B.Num(); ++Bone)
		{
			if (A.Find(B.Names[Bone]) == INDEX_NONE) Out.OnlyInB.Add(B.Names[Bone]);
		}

		for (const FBoneDiff& Diff : Out.Bones)
		{
			Out.MeanDistance += Diff.DistanceCm;
			Out.MeanFrameAngle += Diff.FrameAngle;
			if (Diff.DistanceCm >= Out.MaxDistance) { Out.MaxDistance = Diff.DistanceCm; Out.WorstDistanceBone = Diff.Name; }
			if (Diff.FrameAngle >= Out.MaxFrameAngle) { Out.MaxFrameAngle = Diff.FrameAngle; Out.WorstAngleBone = Diff.Name; }
		}
		if (Out.Bones.Num() > 0)
		{
			Out.MeanDistance /= Out.Bones.Num();
			Out.MeanFrameAngle /= Out.Bones.Num();
		}
		const int32 Smaller = FMath::Min(A.Num(), B.Num());
		Out.SharedRatio = Smaller > 0 ? static_cast<double>(Out.Bones.Num()) / Smaller : 0.0;

		if (Out.Bones.Num() == 0 || Out.SharedRatio < SharedNameRatio)
		{
			Out.Verdict = TEXT("retargetNeeded");
			Out.Reasons.Add(FString::Printf(
				TEXT("Only %d of the smaller rig's %d bones share a name, so bones cannot be paired by name; retarget with an IK Retargeter."),
				Out.Bones.Num(), Smaller));
			return Out;
		}
		if (Out.MaxFrameAngle > AngleTolerance)
		{
			Out.Reasons.Add(FString::Printf(TEXT("Bone frames differ by up to %.1f degrees (%s), over the %.1f degree tolerance."),
				Out.MaxFrameAngle, *Out.WorstAngleBone.ToString(), AngleTolerance));
		}
		if (Out.MaxDistance > DistanceTolerance)
		{
			Out.Reasons.Add(FString::Printf(TEXT("Joints differ by up to %.2f cm (%s)%s, over the %.2f cm tolerance."),
				Out.MaxDistance, *Out.WorstDistanceBone.ToString(), bNormalize ? TEXT(" after matching height and facing") : TEXT(""),
				DistanceTolerance));
		}
		if (!Out.bSameUp) Out.Reasons.Add(FString::Printf(TEXT("Up axes differ (%s against %s)."), *AxisName(A.Up), *AxisName(B.Up)));
		if (!Out.bSameForward) Out.Reasons.Add(FString::Printf(TEXT("Forward axes differ (%s against %s)."), *AxisName(A.Forward), *AxisName(B.Forward)));
		if (FMath::Abs(Out.HeightRatio - 1.0) > HeightRatioTolerance)
		{
			Out.Reasons.Add(FString::Printf(TEXT("Heights differ (%.1f cm against %.1f cm)."), A.Height, B.Height));
		}
		Out.Verdict = Out.Reasons.IsEmpty() ? TEXT("compatible") : TEXT("fitNeeded");
		return Out;
	}

	inline TArray<TSharedPtr<FJsonValue>> NamesToJson(const TArray<FName>& Names)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FName& Name : Names) Out.Add(MakeShared<FJsonValueString>(Name.ToString()));
		return Out;
	}

	inline TSharedPtr<FJsonObject> RigToJson(const FRig& Rig)
	{
		auto Out = MakeShared<FJsonObject>();
		Out->SetStringField(TEXT("source"), Rig.Source);
		Out->SetStringField(TEXT("kind"), Rig.Kind);
		Out->SetNumberField(TEXT("heightCm"), Rig.Height);
		Out->SetStringField(TEXT("heightSource"), Rig.HeightSource);
		Out->SetStringField(TEXT("up"), AxisName(Rig.Up));
		Out->SetObjectField(TEXT("upVector"), MCPVec3ToJsonObject(Rig.UpRaw));
		Out->SetStringField(TEXT("upSource"), Rig.UpSource);
		Out->SetStringField(TEXT("forward"), AxisName(Rig.Forward));
		Out->SetObjectField(TEXT("forwardVector"), MCPVec3ToJsonObject(Rig.ForwardRaw));
		Out->SetStringField(TEXT("forwardSource"), Rig.ForwardSource);
		Out->SetNumberField(TEXT("boneCount"), Rig.Num());
		if (Rig.Num() > 0)
		{
			Out->SetStringField(TEXT("rootBone"), Rig.Names[0].ToString());
			const FVector Scale = Rig.Local[0].GetScale3D();
			Out->SetObjectField(TEXT("rootScale"), MCPVec3ToJsonObject(Scale));
			Out->SetBoolField(TEXT("rootScaleUniform"), Scale.AllComponentsEqual(1.0e-4));
		}
		return Out;
	}

	/** One row per shared bone, in A's bone order. */
	inline TArray<TSharedPtr<FJsonValue>> BonesToJson(const FComparison& C)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FBoneDiff& Diff : C.Bones)
		{
			auto Row = MakeShared<FJsonObject>();
			Row->SetStringField(TEXT("name"), Diff.Name.ToString());
			Row->SetNumberField(TEXT("distanceCm"), Diff.DistanceCm);
			Row->SetNumberField(TEXT("frameAngleDegrees"), Diff.FrameAngle);
			Row->SetStringField(TEXT("primaryAxis"), AxisName(Diff.Axis));
			Row->SetNumberField(TEXT("primaryAxisAngleDegrees"), Diff.AxisAngle);
			Row->SetNumberField(TEXT("rollDegrees"), Diff.Roll);
			Out.Add(MakeShared<FJsonValueObject>(Row));
		}
		return Out;
	}

	inline TSharedPtr<FJsonObject> SummaryToJson(const FComparison& C)
	{
		auto Out = MakeShared<FJsonObject>();
		Out->SetNumberField(TEXT("sharedBoneCount"), C.Bones.Num());
		Out->SetNumberField(TEXT("sharedRatio"), C.SharedRatio);
		Out->SetNumberField(TEXT("maxDistanceCm"), C.MaxDistance);
		Out->SetNumberField(TEXT("meanDistanceCm"), C.MeanDistance);
		Out->SetStringField(TEXT("maxDistanceBone"), C.WorstDistanceBone.IsNone() ? FString() : C.WorstDistanceBone.ToString());
		Out->SetNumberField(TEXT("maxFrameAngleDegrees"), C.MaxFrameAngle);
		Out->SetNumberField(TEXT("meanFrameAngleDegrees"), C.MeanFrameAngle);
		Out->SetStringField(TEXT("maxFrameAngleBone"), C.WorstAngleBone.IsNone() ? FString() : C.WorstAngleBone.ToString());
		return Out;
	}

	inline TSharedPtr<FJsonObject> NormalizationToJson(const FComparison& C)
	{
		auto Out = MakeShared<FJsonObject>();
		Out->SetBoolField(TEXT("applied"), C.bNormalized);
		Out->SetNumberField(TEXT("scale"), C.Align.Scale);
		Out->SetObjectField(TEXT("rotation"), MCPRotatorToJsonObject(C.Align.Rotation.Rotator()));
		Out->SetNumberField(TEXT("heightRatio"), C.HeightRatio);
		return Out;
	}
}
