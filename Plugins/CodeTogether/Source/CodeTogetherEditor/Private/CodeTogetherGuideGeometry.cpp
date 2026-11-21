#include "CodeTogetherDrawing.h"

namespace CodeTogether
{
    bool ProjectGuidePoint(const FVector& Origin, const FVector& Direction, EGuidePlane Plane, double Height, double Snap, FVector2D& Point)
    {
        const FVector Up = Plane == EGuidePlane::Ground ? FVector::RightVector : FVector::UpVector;
        return ProjectOnGuidePlane(Origin, Direction, GuideWorldPoint(FVector2D::ZeroVector, Plane, Height), FVector::ForwardVector, Up, Snap, Point);
    }

    bool ProjectOnGuidePlane(const FVector& RayOrigin, const FVector& Direction, const FVector& PlaneOrigin, const FVector& Right, const FVector& Up, double Snap, FVector2D& Point)
    {
        const FVector Normal = FVector::CrossProduct(Right, Up);
        const double Angle = FVector::DotProduct(Direction, Normal);
        if (FMath::Abs(Angle) < 0.00001)
            return false;
        const double Distance = FVector::DotProduct(PlaneOrigin - RayOrigin, Normal) / Angle;
        if (Distance < 0)
            return false;
        const FVector Local = RayOrigin + Direction * Distance - PlaneOrigin;
        Point = FVector2D(FVector::DotProduct(Local, Right), FVector::DotProduct(Local, Up));
        if (Snap > 0)
            Point = FVector2D(FMath::RoundHalfToEven(Point.X / Snap), FMath::RoundHalfToEven(Point.Y / Snap)) * Snap;
        return true;
    }

    FVector GuideWorldPoint(const FVector2D& Point, EGuidePlane Plane, double Height)
    {
        return Plane == EGuidePlane::Ground ? FVector(Point.X, Point.Y, Height) : FVector(Point.X, Height, Point.Y);
    }

    static bool BrushInterval(const FVector& A, const FVector& B, const FVector2D& Center, double Radius, double& Start, double& End)
    {
        Start = 0;
        End = 1;
        if (A.Z <= 0 || B.Z <= 0)
            return false;

        const FVector2D Offset = FVector2D(A.X, A.Y) - Center;
        const FVector2D Direction(B.X - A.X, B.Y - A.Y);
        const double LengthSquared = Direction.SizeSquared();
        if (LengthSquared < 0.00001)
            return Offset.SizeSquared() < FMath::Square(Radius);

        const double Closest = -FVector2D::DotProduct(Offset, Direction) / LengthSquared;
        const double Remaining = FMath::Square(Radius) - (Offset + Closest * Direction).SizeSquared();
        if (Remaining <= 0)
            return false;

        const double Half = FMath::Sqrt(Remaining / LengthSquared);
        Start = FMath::Clamp(Closest - Half, 0.0, 1.0);
        End = FMath::Clamp(Closest + Half, 0.0, 1.0);
        return End > Start + 0.00001;
    }

    bool ClipGuideWithBrush(TConstArrayView<FVector> Path, const FVector2D& Center, double Radius,
        TFunctionRef<FVector(const FVector&)> Project, TArray<TArray<FVector>>& Remaining)
    {
        Remaining.Reset();
        if (Path.Num() < 2)
            return false;

        TArray<FVector> Piece;
        bool bChanged = false;
        FVector ScreenA = Project(Path[0]);
        for (int32 Index = 1; Index < Path.Num(); ++Index)
        {
            const FVector ScreenB = Project(Path[Index]);
            double Start, End;
            if (BrushInterval(ScreenA, ScreenB, Center, Radius, Start, End))
            {
                if (!bChanged)
                    Piece.Append(Path.GetData(), Index);
                bChanged = true;

                // Convert a screen-space boundary to the corresponding point on the 3D segment.
                const auto WorldPoint = [&](double T) { return FMath::Lerp(Path[Index - 1], Path[Index], T * ScreenA.Z / FMath::Lerp(ScreenB.Z, ScreenA.Z, T)); };
                if (Start > 0)
                {
                    if (Piece.IsEmpty())
                        Piece.Add(Path[Index - 1]);
                    Piece.Add(WorldPoint(Start));
                }
                if (Piece.Num() >= 2)
                    Remaining.Add(MoveTemp(Piece));
                Piece.Reset();

                if (End < 1)
                {
                    Piece.Add(WorldPoint(End));
                    Piece.Add(Path[Index]);
                }
            }
            else if (bChanged)
            {
                if (Piece.IsEmpty())
                    Piece.Add(Path[Index - 1]);
                Piece.Add(Path[Index]);
            }
            ScreenA = ScreenB;
        }

        if (Piece.Num() >= 2)
            Remaining.Add(MoveTemp(Piece));
        return bChanged;
    }

    static void AppendSpline(TConstArrayView<FVector2D> Points, TArray<FVector2D>& Path)
    {
        constexpr int32 Segments = 12;
        Path.Add(Points[0]);
        for (int32 Index = 0; Index < Points.Num() - 1; ++Index)
        {
            const FVector2D A = Points[FMath::Max(0, Index - 1)];
            const FVector2D B = Points[Index];
            const FVector2D C = Points[Index + 1];
            const FVector2D D = Points[FMath::Min(Index + 2, Points.Num() - 1)];
            for (int32 Segment = 1; Segment <= Segments; ++Segment)
            {
                const double T = double(Segment) / Segments;
                const double T2 = T * T;
                Path.Add((2 * B + (C - A) * T + (2 * A - 5 * B + 4 * C - D) * T2 + (-A + 3 * B - 3 * C + D) * T2 * T) * 0.5);
            }
        }
    }

    static void AppendShape(EGuideTool Tool, const FVector2D& Start, FVector2D End, bool bConstrain, TArray<FVector2D>& Path)
    {
        if (bConstrain)
        {
            const FVector2D Delta = End - Start;
            const double Size = FMath::Max(FMath::Abs(Delta.X), FMath::Abs(Delta.Y));
            End = Start + FVector2D(Delta.X < 0 ? -Size : Size, Delta.Y < 0 ? -Size : Size);
        }
        if (FMath::IsNearlyEqual(Start.X, End.X) || FMath::IsNearlyEqual(Start.Y, End.Y))
            return;
        if (Tool == EGuideTool::Rectangle)
        {
            Path.Append({ Start, FVector2D(End.X, Start.Y), End, FVector2D(Start.X, End.Y) });
        }
        else
        {
            constexpr int32 Segments = 48;
            const FVector2D Center = (Start + End) * 0.5;
            const FVector2D Radii = (End - Start) * 0.5;
            for (int32 Index = 0; Index < Segments; ++Index)
            {
                const double Angle = 2 * UE_DOUBLE_PI * Index / Segments;
                Path.Add(Center + FVector2D(FMath::Cos(Angle) * Radii.X, FMath::Sin(Angle) * Radii.Y));
            }
        }
        // Copy the first point before adding to the array that owns it.
        const FVector2D First = Path[0];
        Path.Add(First);
    }

    void BuildGuidePath(EGuideTool Tool, TConstArrayView<FVector2D> Points, bool bConstrain, double Smoothing, TArray<FVector2D>& Path)
    {
        Path.Reset();
        if (Points.Num() < 2)
            return;
        switch (Tool)
        {
            case EGuideTool::Line:
                Path.Append({ Points[0], Points.Last() });
                break;
            case EGuideTool::Pencil:
                Path.Add(Points[0]);
                for (int32 Index = 1; Index < Points.Num() - 1; ++Index)
                    Path.Add(FMath::Lerp(Points[Index], (Points[Index - 1] + Points[Index + 1]) * 0.5, Smoothing));
                Path.Add(Points.Last());
                break;
            case EGuideTool::Spline:
                AppendSpline(Points, Path);
                break;
            case EGuideTool::Oval:
            case EGuideTool::Rectangle:
                AppendShape(Tool, Points[0], Points.Last(), bConstrain, Path);
                break;
            default:
                break;
        }
    }
}
