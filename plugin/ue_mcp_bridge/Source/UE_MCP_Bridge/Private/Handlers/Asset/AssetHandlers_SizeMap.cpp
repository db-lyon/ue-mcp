// asset(size_map) (#2154): the editor's Size Map (disk size) for many roots in
// one call. Each root's closure over its package dependencies (hard only by
// default, as the Size Map counts them) is summed from the package files on
// disk, with the heaviest packages, the share each direct dependency pulls in,
// the shortest chain to any named target, and roots whose closures are the same
// set (a cycle of hard references) grouped as one cluster.

#include "AssetHandlers.h"
#include "HandlerRegistry.h"
#include "HandlerUtils.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "AssetRegistry/ARFilter.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/FileManager.h"
#include "Misc/Crc.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"

namespace MCPSizeMap
{
	struct FContext
	{
		IAssetRegistry* Registry = nullptr;
		UE::AssetRegistry::FDependencyQuery Query;
		TMap<FName, TArray<FName>> Deps;
		TMap<FName, int64> Bytes;
		TMap<FName, FString> Classes;
	};

	const TArray<FName>& DependenciesOf(FContext& C, FName Package)
	{
		if (const TArray<FName>* Found = C.Deps.Find(Package)) return *Found;
		TArray<FName> Raw, Kept;
		C.Registry->GetDependencies(Package, Raw, UE::AssetRegistry::EDependencyCategory::Package, C.Query);
		for (const FName& D : Raw)
		{
			const FString S = D.ToString();
			// Script packages are code, not content; they have no file and the Size Map leaves them out.
			if (S.StartsWith(TEXT("/Script/")) || S.StartsWith(TEXT("/Memory/")) || S.StartsWith(TEXT("/Temp/"))) continue;
			Kept.Add(D);
		}
		return C.Deps.Add(Package, MoveTemp(Kept));
	}

	int64 SizeOf(FContext& C, FName Package)
	{
		if (const int64* Found = C.Bytes.Find(Package)) return *Found;
		int64 Total = 0;
		FString Base;
		if (FPackageName::TryConvertLongPackageNameToFilename(Package.ToString(), Base))
		{
			static const TCHAR* Extensions[] = { TEXT(".uasset"), TEXT(".umap"), TEXT(".uexp"), TEXT(".ubulk"), TEXT(".uptnl") };
			for (const TCHAR* Ext : Extensions)
			{
				const int64 Size = IFileManager::Get().FileSize(*(Base + Ext));
				if (Size > 0) Total += Size;
			}
		}
		return C.Bytes.Add(Package, Total);
	}

	const FString& ClassOf(FContext& C, FName Package)
	{
		if (const FString* Found = C.Classes.Find(Package)) return *Found;
		TArray<FAssetData> Assets;
		C.Registry->GetAssetsByPackageName(Package, Assets);
		FString Class;
		for (const FAssetData& A : Assets)
		{
			if (A.IsUAsset() || Class.IsEmpty()) Class = A.AssetClassPath.GetAssetName().ToString();
			if (A.IsUAsset()) break;
		}
		return C.Classes.Add(Package, Class);
	}

	/** Breadth-first closure of Root including Root, with each package's parent on the first path to it. */
	void Closure(FContext& C, FName Root, TArray<FName>& OutOrder, TMap<FName, FName>& OutParent, int32 MaxPackages, bool& bOutTruncated)
	{
		OutParent.Add(Root, NAME_None);
		OutOrder.Add(Root);
		for (int32 Head = 0; Head < OutOrder.Num(); ++Head)
		{
			for (const FName& D : DependenciesOf(C, OutOrder[Head]))
			{
				if (OutParent.Contains(D)) continue;
				if (OutOrder.Num() >= MaxPackages) { bOutTruncated = true; return; }
				OutParent.Add(D, OutOrder[Head]);
				OutOrder.Add(D);
			}
		}
	}

	FName ToPackage(const FString& In)
	{
		return FName(*FPackageName::ObjectPathToPackageName(FPackageName::ExportTextPathToObjectPath(In.TrimStartAndEnd())));
	}
}

TSharedPtr<FJsonValue> FAssetHandlers::SizeMap(const TSharedPtr<FJsonObject>& Params)
{
	using namespace MCPSizeMap;
	MCPReadParamsAhead(Params, { TEXT("assetPaths"), TEXT("directory"), TEXT("recursive"), TEXT("includeSoft"), TEXT("topN"), TEXT("pathsTo"), TEXT("directBreakdown"), TEXT("maxPackages") });
	const TArray<TSharedPtr<FJsonValue>>* PathsArray = nullptr;
	const bool bHasPaths = TryGetArrayParam(Params, TEXT("assetPaths"), PathsArray) && PathsArray;
	const FString Directory = OptionalString(Params, TEXT("directory"));
	const bool bRecursive = OptionalBool(Params, TEXT("recursive"), true);
	const bool bIncludeSoft = OptionalBool(Params, TEXT("includeSoft"), false);
	const int32 TopN = FMath::Clamp(OptionalInt(Params, TEXT("topN"), 20), 1, 500);
	const bool bDirectBreakdown = OptionalBool(Params, TEXT("directBreakdown"), true);
	const int32 MaxPackages = FMath::Clamp(OptionalInt(Params, TEXT("maxPackages"), 50000), 1, 1000000);
	const TArray<TSharedPtr<FJsonValue>>* TargetsArray = nullptr;
	TryGetArrayParam(Params, TEXT("pathsTo"), TargetsArray);
	if (bHasPaths == !Directory.IsEmpty()) return MCPError(TEXT("Pass assetPaths or directory, not both."));

	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TArray<FName> Roots;
	if (bHasPaths)
	{
		for (const TSharedPtr<FJsonValue>& V : *PathsArray)
		{
			FString S;
			if (V.IsValid() && V->TryGetString(S) && !S.TrimStartAndEnd().IsEmpty()) Roots.AddUnique(ToPackage(S));
		}
	}
	else
	{
		FARFilter Filter;
		FString Folder = Directory.TrimStartAndEnd();
		Folder.RemoveFromEnd(TEXT("/"));
		if (!Folder.StartsWith(TEXT("/"))) Folder = TEXT("/") + Folder;
		Filter.PackagePaths.Add(FName(*Folder));
		Filter.bRecursivePaths = bRecursive;
		TArray<FAssetData> Assets;
		Registry.GetAssets(Filter, Assets);
		for (const FAssetData& A : Assets) Roots.AddUnique(A.PackageName);
		Roots.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	}
	if (Roots.Num() == 0) return MCPError(TEXT("No packages to measure: assetPaths was empty or the directory holds no assets."));
	if (Roots.Num() > 2000) return MCPError(FString::Printf(TEXT("%d roots; pass at most 2000 (narrow the directory or pass assetPaths)."), Roots.Num()));

	TArray<FName> Targets;
	if (TargetsArray)
	{
		for (const TSharedPtr<FJsonValue>& V : *TargetsArray)
		{
			FString S;
			if (V.IsValid() && V->TryGetString(S) && !S.TrimStartAndEnd().IsEmpty()) Targets.AddUnique(ToPackage(S));
		}
	}

	// A package saved this session can sit in the registry with the dependencies
	// it had when created (none). Rescanning the roots' files reads the saved
	// header, which is what the size map measures.
	{
		TArray<FString> Files;
		for (const FName& Root : Roots)
		{
			FString File;
			if (FPackageName::DoesPackageExist(Root.ToString(), &File)) Files.Add(FPaths::ConvertRelativePathToFull(File));
		}
		if (Files.Num() > 0 && Files.Num() <= 500) Registry.ScanFilesSynchronous(Files, /*bForceRescan*/ true);
	}

	FContext C;
	C.Registry = &Registry;
	C.Query = UE::AssetRegistry::FDependencyQuery(bIncludeSoft ? UE::AssetRegistry::EDependencyQuery::NoRequirements : UE::AssetRegistry::EDependencyQuery::Hard);

	TArray<TSharedPtr<FJsonValue>> RootRows;
	TArray<FString> Missing;
	TMap<uint32, TArray<FString>> ClusterRoots;
	TMap<uint32, TPair<int64, int32>> ClusterSize;
	for (const FName& Root : Roots)
	{
		TArray<FAssetData> RootAssets;
		// In-memory assets count too: a package saved this session may not be
		// in the on-disk cache yet, and its size still comes from its file.
		Registry.GetAssetsByPackageName(Root, RootAssets);
		if (RootAssets.Num() == 0)
		{
			Missing.Add(Root.ToString());
			continue;
		}
		TArray<FName> Order;
		TMap<FName, FName> Parent;
		bool bTruncated = false;
		Closure(C, Root, Order, Parent, MaxPackages, bTruncated);

		int64 Total = 0;
		TArray<TPair<int64, FName>> Sized;
		for (const FName& P : Order)
		{
			const int64 Size = SizeOf(C, P);
			Total += Size;
			Sized.Add({ Size, P });
		}
		Sized.Sort([](const TPair<int64, FName>& A, const TPair<int64, FName>& B) { return A.Key > B.Key; });

		auto Row = MakeShared<FJsonObject>();
		Row->SetStringField(TEXT("root"), Root.ToString());
		Row->SetStringField(TEXT("class"), ClassOf(C, Root));
		Row->SetNumberField(TEXT("ownBytes"), (double)SizeOf(C, Root));
		Row->SetNumberField(TEXT("totalBytes"), (double)Total);
		Row->SetNumberField(TEXT("totalMB"), FMath::RoundToDouble(Total / 10485.76) / 100.0);
		Row->SetNumberField(TEXT("packageCount"), Order.Num());
		if (bTruncated) Row->SetBoolField(TEXT("truncatedAtMaxPackages"), true);

		TArray<TSharedPtr<FJsonValue>> Top;
		for (int32 I = 0; I < Sized.Num() && Top.Num() < TopN; ++I)
		{
			auto P = MakeShared<FJsonObject>();
			P->SetStringField(TEXT("package"), Sized[I].Value.ToString());
			P->SetStringField(TEXT("class"), ClassOf(C, Sized[I].Value));
			P->SetNumberField(TEXT("bytes"), (double)Sized[I].Key);
			Top.Add(MakeShared<FJsonValueObject>(P));
		}
		Row->SetArrayField(TEXT("topPackages"), Top);

		if (bDirectBreakdown)
		{
			// What removing one direct dependency's edge could save at most: the
			// size of that dependency's own closure.
			TArray<TPair<int64, TSharedPtr<FJsonObject>>> Direct;
			for (const FName& D : DependenciesOf(C, Root))
			{
				TArray<FName> SubOrder;
				TMap<FName, FName> SubParent;
				bool bSubTruncated = false;
				Closure(C, D, SubOrder, SubParent, MaxPackages, bSubTruncated);
				int64 SubTotal = 0;
				for (const FName& P : SubOrder) SubTotal += SizeOf(C, P);
				auto Dep = MakeShared<FJsonObject>();
				Dep->SetStringField(TEXT("package"), D.ToString());
				Dep->SetStringField(TEXT("class"), ClassOf(C, D));
				Dep->SetNumberField(TEXT("closureBytes"), (double)SubTotal);
				Dep->SetNumberField(TEXT("closurePackageCount"), SubOrder.Num());
				Direct.Add({ SubTotal, Dep });
			}
			Direct.Sort([](const TPair<int64, TSharedPtr<FJsonObject>>& A, const TPair<int64, TSharedPtr<FJsonObject>>& B) { return A.Key > B.Key; });
			TArray<TSharedPtr<FJsonValue>> DirectRows;
			for (int32 I = 0; I < Direct.Num() && I < TopN; ++I) DirectRows.Add(MakeShared<FJsonValueObject>(Direct[I].Value));
			Row->SetArrayField(TEXT("directDependencies"), DirectRows);
			Row->SetNumberField(TEXT("directDependencyCount"), Direct.Num());
		}

		if (Targets.Num() > 0)
		{
			auto Paths = MakeShared<FJsonObject>();
			for (const FName& Target : Targets)
			{
				if (!Parent.Contains(Target)) { Paths->SetField(Target.ToString(), MakeShared<FJsonValueNull>()); continue; }
				TArray<TSharedPtr<FJsonValue>> Chain;
				for (FName At = Target; !At.IsNone(); At = Parent[At]) Chain.Insert(MakeShared<FJsonValueString>(At.ToString()), 0);
				Paths->SetArrayField(Target.ToString(), Chain);
			}
			Row->SetObjectField(TEXT("pathsTo"), Paths);
		}

		// Roots whose closures hold the same packages pull each other in.
		TArray<FName> Sorted = Order;
		Sorted.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		uint32 Hash = 0;
		for (const FName& P : Sorted) Hash = FCrc::StrCrc32(*P.ToString(), Hash);
		ClusterRoots.FindOrAdd(Hash).Add(Root.ToString());
		ClusterSize.Add(Hash, { Total, Order.Num() });
		RootRows.Add(MakeShared<FJsonValueObject>(Row));
	}

	TArray<TSharedPtr<FJsonValue>> Clusters;
	for (const auto& Pair : ClusterRoots)
	{
		if (Pair.Value.Num() < 2) continue;
		auto Cluster = MakeShared<FJsonObject>();
		TArray<TSharedPtr<FJsonValue>> Names;
		for (const FString& R : Pair.Value) Names.Add(MakeShared<FJsonValueString>(R));
		Cluster->SetArrayField(TEXT("roots"), Names);
		Cluster->SetNumberField(TEXT("totalBytes"), (double)ClusterSize[Pair.Key].Key);
		Cluster->SetNumberField(TEXT("packageCount"), ClusterSize[Pair.Key].Value);
		Clusters.Add(MakeShared<FJsonValueObject>(Cluster));
	}

	auto Result = MCPSuccess();
	Result->SetStringField(TEXT("dependencies"), bIncludeSoft ? TEXT("hard and soft") : TEXT("hard"));
	Result->SetNumberField(TEXT("rootCount"), RootRows.Num());
	Result->SetArrayField(TEXT("roots"), RootRows);
	Result->SetArrayField(TEXT("sharedClusters"), Clusters);
	if (Missing.Num() > 0)
	{
		TArray<TSharedPtr<FJsonValue>> MissingRows;
		for (const FString& M : Missing) MissingRows.Add(MakeShared<FJsonValueString>(M));
		Result->SetArrayField(TEXT("notFound"), MissingRows);
	}
	Result->SetStringField(TEXT("sizeNote"), TEXT("Bytes are the package files on disk (.uasset, .umap, .uexp, .ubulk, .uptnl), as the Size Map's disk size counts them; unsaved changes are not included."));
	return MCPResult(Result);
}
