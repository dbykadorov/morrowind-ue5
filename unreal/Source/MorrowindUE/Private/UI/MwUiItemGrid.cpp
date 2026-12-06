/* MwUiItemGrid.cpp */
#include "UI/MwUiItemGrid.h"
#include "Data/MwContent.h"
#include "Data/MwEsmParse.h"
#include "Engine/Texture2D.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/PlatformFilemanager.h"
#include "Misc/Paths.h"
#include "MwLog.h"
#include "Rendering/DrawElements.h"
#include "Styling/SlateBrush.h"
#include "UI/MwUiTheme.h"
#include "UI/MwUiWidgets.h"
#include "UI/SMwText.h"
#include "World/MwWorldState.h"

// ------------------------------------------------------------------ the model

FString MwItemGrid::IconPath(const FString& Icon)
{
	if (Icon.IsEmpty())
	{
		return FString();
	}
	// ESM::Record::calculateIconPath: "icons\\" + the field of the record, the whole thing lower cased.
	FString Path = Icon;
	Path.ReplaceInline(TEXT("\\"), TEXT("/"));
	return FString::Printf(TEXT("icons/%s"), *Path.ToLower());
}

const FSlateBrush* MwItemGrid::FindIconBrush(const FMwUiTheme& Theme, const FString& Icon)
{
	const FString Path = IconPath(Icon);
	if (Path.IsEmpty())
	{
		return nullptr;
	}
	if (const FSlateBrush* Brush = Theme.Image(Path))
	{
		return Brush;
	}
	// SceneManager::findIcon of mwrender: a record that names its icon without an extension is tried with .dds
	// and then with .tga. Morrowind.esm always names one, so this only matters for the records of an ESP.
	if (FPaths::GetExtension(Path).IsEmpty())
	{
		if (const FSlateBrush* Brush = Theme.Image(Path + TEXT(".dds")))
		{
			return Brush;
		}
		if (const FSlateBrush* Brush = Theme.Image(Path + TEXT(".tga")))
		{
			return Brush;
		}
	}
	return nullptr;
}

int32 MwItemGrid::TypeOrder(const FString& RecordType)
{
	// getTypeOrder of sortfilteritemmodel.cpp, over the four character codes of the records.
	static const TMap<FString, int32> Order
	{
		{ TEXT("WEAP"), 0 },
		{ TEXT("ARMO"), 1 },
		{ TEXT("CLOT"), 2 },
		{ TEXT("ALCH"), 3 },
		{ TEXT("INGR"), 4 },
		{ TEXT("APPA"), 5 },
		{ TEXT("BOOK"), 6 },
		{ TEXT("LIGH"), 7 },
		{ TEXT("MISC"), 8 },
		{ TEXT("LOCK"), 9 },
		{ TEXT("REPA"), 10 },
		{ TEXT("PROB"), 11 },
	};
	const int32* Found = Order.Find(RecordType.ToUpper());
	return Found ? *Found : 0;
}

uint32 MwItemGrid::CategoryOf(const FString& RecordType, bool bEnchanted)
{
	// The switch of SortFilterItemModel::filterAccepts.
	uint32 Category = 0;
	const FString Type = RecordType.ToUpper();
	if (Type == TEXT("ARMO") || Type == TEXT("CLOT"))
	{
		Category = Apparel;
	}
	else if (Type == TEXT("WEAP"))
	{
		Category = Weapon;
	}
	else if (Type == TEXT("INGR") || Type == TEXT("ALCH"))
	{
		Category = Magic;
	}
	else
	{
		// MISC, REPA, LOCK, LIGH, APPA, BOOK, PROB.
		Category = Misc;
	}
	if (bEnchanted)
	{
		// "if (item.mFlags & ItemStack::Flag_Enchanted) category |= Category_Magic;"
		Category |= Magic;
	}
	return Category;
}

bool MwItemGrid::CompareCells(const FCell& Left, const FCell& Right)
{
	// Compare of sortfilteritemmodel.cpp. The first key of OpenMW is ItemStack::mType (normal, equipped, barter);
	// there is no equipment yet (spec 2 of the step 22 design), so the grid starts at the record type.
	if (Left.TypeOrder != Right.TypeOrder)
	{
		return Left.TypeOrder < Right.TypeOrder;
	}
	// "Utf8Stream::lowerCaseUtf8(name)" and a plain string compare.
	const int32 NameCmp = Left.Name.ToLower().Compare(Right.Name.ToLower());
	if (NameCmp != 0)
	{
		return NameCmp < 0;
	}
	// The enchantment: a constant effect first, then the fuller charge, an unenchanted thing last.
	if (Left.ChargePercent != Right.ChargePercent)
	{
		return Left.ChargePercent > Right.ChargePercent;
	}
	// The condition, when both things have one.
	if (Left.Health >= 0 && Right.Health >= 0 && Left.Health != Right.Health)
	{
		return Left.Health > Right.Health;
	}
	if (Left.UsageTime != Right.UsageTime)
	{
		return Left.UsageTime > Right.UsageTime;
	}
	if (Left.Value != Right.Value)
	{
		return Left.Value > Right.Value;
	}
	if (!FMath::IsNearlyEqual(Left.Weight, Right.Weight))
	{
		return Left.Weight > Right.Weight;
	}
	return Left.Id.Compare(Right.Id) < 0;
}

bool MwItemGrid::CellFor(const FString& Id, int32 Count, const FMwContent& Content,
	const MwTooltip::FSettings& Settings, FCell& Out)
{
	MwTooltip::FRecord Record;
	if (Id.IsEmpty() || !MwTooltip::RecordFor(Id, Content, Record))
	{
		return false;
	}
	Out.Id = Id;
	Out.Count = Count;
	Out.Record = Record.Record;
	Out.Name = MwTooltip::NameOf(Record);
	Out.Icon = Record.Icon;
	Out.Weight = Record.Weight;
	Out.Value = static_cast<int32>(Record.Value);
	Out.TypeOrder = TypeOrder(Record.Record);

	// The enchantment of the record: the flag of ItemStack::Flag_Enchanted and the charge key of the order.
	Out.bEnchanted = !Record.Enchant.IsEmpty();
	Out.ChargePercent = -1;
	if (Out.bEnchanted)
	{
		const FMwEsmEnchantment* Ench = Content.Enchantments.Find(Record.Enchant.ToLower());
		// A constant effect is 101; a thing that wears out is at the charge of its reference, and an item that
		// the player picked up out of a record of the ESM still has all of it.
		Out.ChargePercent = (Ench && Ench->Type == MwTooltip::EnchantmentWhenStrikes) || (Ench && Ench->Type == MwTooltip::EnchantmentWhenUsed)
			? 100 : 101;
	}
	// The condition: Class::hasItemHealth, which a record of Data/MwEsmParse.h answers by its own health.
	Out.Health = Record.Health > 0 ? Record.Health : -1;
	// Light::getRemainingUsageTime: the time of the record, for a light.
	Out.UsageTime = Record.Record == TEXT("LIGH") ? Record.Time : 0;
	Out.Category = CategoryOf(Record.Record, Out.bEnchanted);

	// The tooltip of the stack: the same lines the label under the crosshair shows (Data/MwTooltip.h).
	MwTooltip::FInfo Info;
	if (MwTooltip::ForReference(Id, nullptr, Count, Content, Info, Settings))
	{
		Out.ToolTip = FString::Join(Info.Lines, TEXT("\n"));
	}
	return true;
}

TArray<MwItemGrid::FCell> MwItemGrid::Build(const TArray<FStack>& Stacks, const FMwContent& Content,
	uint32 Category, const MwTooltip::FSettings& Settings)
{
	TArray<FCell> Cells;
	for (const FStack& Stack : Stacks)
	{
		if (Stack.Count <= 0)
		{
			continue;
		}
		FCell Cell;
		if (!CellFor(Stack.Id, Stack.Count, Content, Settings, Cell))
		{
			continue;
		}
		// filterAccepts: "if (!(category & mCategory)) return false;" - All is the mask that has every bit.
		if (!(Cell.Category & Category))
		{
			continue;
		}
		Cells.Add(MoveTemp(Cell));
	}
	Cells.StableSort([](const FCell& A, const FCell& B) { return CompareCells(A, B); });
	return Cells;
}

int32 MwItemGrid::RowsFor(float Height)
{
	// ItemView::layoutWidgets: "int rows = maxHeight/42; rows = std::max(rows, 1);".
	return FMath::Max(1, FMath::FloorToInt(Height / CellSize));
}

FIntPoint MwItemGrid::CellPosition(int32 Index, int32 Rows)
{
	// The cells fill a column before the next one: y += 42, and when the column is full x += 42.
	const int32 R = FMath::Max(1, Rows);
	return FIntPoint(Index / R, Index % R);
}

int32 MwItemGrid::ColumnsFor(int32 NumItems, int32 Rows)
{
	const int32 R = FMath::Max(1, Rows);
	return NumItems > 0 ? (NumItems + R - 1) / R : 0;
}

bool MwItemGrid::TakeStack(UMwWorldState& State, const FString& CellKey, uint32 RefNum, const FString& Id)
{
	const MwItems::FContents* Contents = State.ContainerContents(CellKey, RefNum);
	if (Contents == nullptr)
	{
		return false;
	}
	// The click of the container window moves the whole stack (spec 3.3: no count dialog yet).
	for (const MwLeveled::FInventoryEntry& Entry : Contents->Items)
	{
		if (Entry.Id.Equals(Id, ESearchCase::IgnoreCase) && Entry.Count > 0)
		{
			return State.TakeFrom(CellKey, RefNum, Entry.Id, Entry.Count);
		}
	}
	return false;
}

bool MwItemGrid::PutStack(UMwWorldState& State, const FString& CellKey, uint32 RefNum, const FString& Id)
{
	const int32 Count = State.Count(Id);
	return Count > 0 && State.Put(CellKey, RefNum, Id, Count);
}

// ------------------------------------------------------------------ the widget

void SMwItemGrid::Construct(const FArguments& InArgs)
{
	Theme = InArgs._Theme;
	Cell = InArgs._CellSize > 0.0f ? InArgs._CellSize : MwItemGrid::CellSize;
	TextScale = FMath::Max(1, InArgs._TextScale);
	OnClicked = InArgs._OnClicked;
	SetVisibility(EVisibility::Visible);
}

void SMwItemGrid::SetItems(const TArray<MwItemGrid::FCell>& InItems)
{
	Items = InItems;
	Hovered = INDEX_NONE;
	// The scroll stays where it was when the list still needs it: taking one item out of a full column should
	// not jump the view back to the first one.
	FirstVisibleColumn = FMath::Clamp(FirstVisibleColumn, 0,
		FMath::Max(0, MwItemGrid::ColumnsFor(Items.Num(), MwItemGrid::RowsFor(LastHeight)) - 1));
}

int32 SMwItemGrid::Rows() const
{
	return MwItemGrid::RowsFor(LastHeight);
}

int32 SMwItemGrid::Columns() const
{
	return MwItemGrid::ColumnsFor(Items.Num(), Rows());
}
void SMwItemGrid::SetFirstColumn(int32 InColumn)
{
	FirstVisibleColumn = FMath::Clamp(InColumn, 0, FMath::Max(0, Columns() - 1));
}

void SMwItemGrid::SetToolTip(const TSharedPtr<SMwTooltip>& InToolTip)
{
	ToolTip = InToolTip;
	if (InToolTip.IsValid())
	{
		InToolTip->SetVisibility(Hovered == INDEX_NONE ? EVisibility::Collapsed : EVisibility::Visible);
	}
}

FVector2D SMwItemGrid::ToolTipOffset() const
{
	float TipW = 0.0f, TipH = 0.0f;
	if (const TSharedPtr<SMwTooltip> Tip = ToolTip.Pin())
	{
		TipW = static_cast<float>(Tip->GetDesiredSize().X);
		TipH = static_cast<float>(Tip->GetDesiredSize().Y);
	}
	if (Hovered == INDEX_NONE)
	{
		return FVector2D(LastWidth, LastHeight);
	}
	const FIntPoint At = MwItemGrid::CellPosition(Hovered, Rows());
	const float X = static_cast<float>(At.X - FirstVisibleColumn) * Cell;
	const float Y = static_cast<float>(At.Y) * Cell;
	// The tooltip of the game follows the pointer; here it sits by the cell it belongs to, on the side that has
	// room for it, so a frame of the grid shows the box without covering the cell.
	if (X + Cell + 6.0f + TipW <= LastWidth)
	{
		return FVector2D(X + Cell + 6.0f, FMath::Max(0.0f, FMath::Min(Y, LastHeight - TipH)));
	}
	if (X - 6.0f - TipW >= 0.0f)
	{
		return FVector2D(X - 6.0f - TipW, FMath::Max(0.0f, FMath::Min(Y, LastHeight - TipH)));
	}
	return FVector2D(X, FMath::Max(0.0f, FMath::Min(Y + Cell + 6.0f, LastHeight - TipH)));
}

int32 SMwItemGrid::CellAt(const FVector2D& Local) const
{
	if (Local.X < 0.0 || Local.Y < 0.0)
	{
		return INDEX_NONE;
	}
	const int32 Rows = this->Rows();
	const int32 Column = FMath::FloorToInt(Local.X / Cell) + FirstVisibleColumn;
	const int32 Row = FMath::FloorToInt(Local.Y / Cell);
	if (Row < 0 || Row >= Rows)
	{
		return INDEX_NONE;
	}
	const int32 Index = Column * Rows + Row;
	return (Index >= 0 && Index < Items.Num()) ? Index : INDEX_NONE;
}

int32 SMwItemGrid::IndexOfItem(const FString& ItemId) const
{
	for (int32 I = 0; I < Items.Num(); ++I)
	{
		if (Items[I].Id.Equals(ItemId, ESearchCase::IgnoreCase))
		{
			return I;
		}
	}
	return INDEX_NONE;
}

bool SMwItemGrid::CellCenter(int32 Index, FVector2D& OutCenter) const
{
	if (!Items.IsValidIndex(Index))
	{
		return false;
	}
	// The cell of the item, and the middle of it in the local space of the grid (CellAt reads the same map).
	const FIntPoint At = MwItemGrid::CellPosition(Index, Rows());
	const float X = static_cast<float>(At.X - FirstVisibleColumn) * Cell + Cell * 0.5f;
	const float Y = static_cast<float>(At.Y) * Cell + Cell * 0.5f;
	if (X < 0.0f || X >= LastWidth || Y >= LastHeight)
	{
		// The cell is scrolled out of the grid: the point would land on another one.
		return false;
	}
	const FGeometry Geometry = GetTickSpaceGeometry();
	OutCenter = Geometry.LocalToAbsolute(FVector2D(X, Y));
	return true;
}

FReply SMwItemGrid::OnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (Event.GetEffectingButton() != EKeys::LeftMouseButton)
	{
		return FReply::Unhandled();
	}
	const int32 Index = CellAt(Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition()));
	if (Index == INDEX_NONE)
	{
		return FReply::Unhandled();
	}
	UE_LOG(LogMw, Display, TEXT("mw grid: click '%s' x%d"), *Items[Index].Id, Items[Index].Count);
	OnClicked.ExecuteIfBound(Items[Index].Id);
	return FReply::Handled();
}

FReply SMwItemGrid::OnMouseMove(const FGeometry& Geometry, const FPointerEvent& Event)
{
	const FVector2D Local = Geometry.AbsoluteToLocal(Event.GetScreenSpacePosition());
	const int32 Index = CellAt(Local);
	if (Index != Hovered)
	{
		Hovered = Index;
		if (const TSharedPtr<SMwTooltip> Tip = ToolTip.Pin())
		{
			Tip->SetText(Hovered == INDEX_NONE ? FText::GetEmpty()
				: FText::FromString(Items[Hovered].ToolTip));
			// The box must not take the pointer away from the cell it belongs to.
			Tip->SetVisibility(Hovered == INDEX_NONE ? EVisibility::Collapsed : EVisibility::HitTestInvisible);
		}
	}
	return FReply::Unhandled();
}

void SMwItemGrid::OnMouseLeave(const FPointerEvent&)
{
	if (Hovered != INDEX_NONE)
	{
		Hovered = INDEX_NONE;
		if (const TSharedPtr<SMwTooltip> Tip = ToolTip.Pin())
		{
			Tip->SetText(FText::GetEmpty());
			Tip->SetVisibility(EVisibility::Collapsed);
		}
	}}

FReply SMwItemGrid::OnMouseWheel(const FGeometry&, const FPointerEvent& Event)
{
	if (Columns() <= 1)
	{
		return FReply::Unhandled();
	}
	// The view is filled column by column, so the wheel moves a column at a time.
	SetFirstColumn(FirstVisibleColumn + (Event.GetWheelDelta() > 0 ? -1 : 1));
	return FReply::Handled();
}

FVector2D SMwItemGrid::ComputeDesiredSize(float) const
{
	// The grid takes the room the window gives it; the cells are laid out in what it ends up with.
	return FVector2D(Cell * 4.0, Cell * 4.0);
}

int32 SMwItemGrid::OnPaint(const FPaintArgs& Args, const FGeometry& AllottedGeometry, const FSlateRect& MyCullingRect,
	FSlateWindowElementList& OutDrawElements, int32 LayerId, const FWidgetStyle& InWidgetStyle, bool) const
{
	LastHeight = static_cast<float>(AllottedGeometry.Size.Y);
	LastWidth = static_cast<float>(AllottedGeometry.Size.X);
	const int32 Rows = MwItemGrid::RowsFor(LastHeight);
	const int32 Cols = MwItemGrid::ColumnsFor(Items.Num(), Rows);
	FirstVisibleColumn = FMath::Clamp(FirstVisibleColumn, 0, FMath::Max(0, Cols - 1));
	int32 Layer = LayerId;
	if (!Theme.IsValid() || Items.IsEmpty())
	{
		return Layer;
	}
	const FLinearColor Tint = InWidgetStyle.GetColorAndOpacityTint();
	const FMwBitmapFont* Face = Theme->Face();
	UTexture2D* Atlas = Theme->FaceAtlas();

	for (int32 I = 0; I < Items.Num(); ++I)
	{
		const FIntPoint At = MwItemGrid::CellPosition(I, Rows);
		const float X = static_cast<float>(At.X - FirstVisibleColumn) * Cell;
		const float Y = static_cast<float>(At.Y) * Cell;
		if (X >= LastWidth || Y >= LastHeight)
		{
			// The rest of the columns are off the widget too.
			if (X >= LastWidth)
			{
				break;
			}
			continue;
		}
		const MwItemGrid::FCell& Item = Items[I];

		// The icon, centred in the cell at its own size: the DynamicImage of the MW_ItemIcon skin is
		// "coord 0,0,42,42 align Center" and takes the size of the texture.
		if (const FSlateBrush* Icon = MwItemGrid::FindIconBrush(*Theme, Item.Icon))
		{
			if (FMwUiTheme::Drawable(Icon))
			{
				const FVector2D Size = Icon->ImageSize;
				const float W = FMath::Min(Cell, Size.X > 0.0f ? Size.X : Cell);
				const float H = FMath::Min(Cell, Size.Y > 0.0f ? Size.Y : Cell);
				FSlateDrawElement::MakeBox(OutDrawElements, Layer++,
					AllottedGeometry.ToPaintGeometry(FVector2f(W, H),
						FSlateLayoutTransform(FVector2f(static_cast<float>(X + (Cell - W) * 0.5f),
							static_cast<float>(Y + (Cell - H) * 0.5f)))),
					Icon, ESlateDrawEffect::None, Tint);
			}
		}

		// The count of a stack in the bottom right of the cell (the Count child of MW_ItemIcon, a 24x18 box at
		// 25,24 aligned bottom right, and ItemWidget::setCount, which hides it for a single one).
		if (Item.Count > 1 && Face)
		{
			const FString Text = FString::FromInt(Item.Count);
			FMwTextLayoutOptions Options;
			Options.Scale = TextScale;
			Options.Align = EMwTextAlign::Right;
			Options.WrapWidth = Cell - 2.0f;
			const FMwTextLayout Laid = MwLayoutText(*Face, Text, Options);
			const float TextX = static_cast<float>(X) + 2.0f;
			const float TextY = static_cast<float>(Y + Cell) - Laid.Height - 1.0f;
			const FGeometry Geom = AllottedGeometry.MakeChild(FVector2f(Cell - 2.0f, Laid.Height),
				FSlateLayoutTransform(FVector2f(TextX, TextY)));
			// The number sits over an icon of any colour, so it is drawn twice: the dark edge of the game's
			// Text skin first, the ink of the skin over it.
			const FGeometry Shadow = AllottedGeometry.MakeChild(FVector2f(Cell - 2.0f, Laid.Height),
				FSlateLayoutTransform(FVector2f(TextX + 1.0, TextY + 1.0)));
			Layer = MwDrawTextLayout(OutDrawElements, Layer, Shadow, Laid, Atlas, FLinearColor::Black * Tint);
			Layer = MwDrawTextLayout(OutDrawElements, Layer, Geom, Laid, Atlas, Theme->Text() * Tint);
		}
	}
	return Layer;
}
