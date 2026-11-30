#include "ChaosImpactQr.h"

namespace
{
	// Error correction M, versions 0..10 (0 unused): ECC codewords per block, and the number of blocks.
	constexpr int32 EccPerBlockM[11] = {-1, 10, 16, 26, 18, 24, 16, 18, 22, 22, 26};
	constexpr int32 BlocksM[11] = {-1, 1, 1, 1, 2, 2, 4, 4, 4, 5, 5};
	// The format's error correction bits for M.
	constexpr int32 FormatBitsM = 0;

	int32 RawDataModules(const int32 Version)
	{
		int32 Result = (16 * Version + 128) * Version + 64;
		if (Version >= 2)
		{
			const int32 Align = Version / 7 + 2;
			Result -= (25 * Align - 10) * Align - 55;
			if (Version >= 7)
			{
				Result -= 36;
			}
		}
		return Result;
	}

	int32 DataCodewords(const int32 Version)
	{
		return RawDataModules(Version) / 8 - EccPerBlockM[Version] * BlocksM[Version];
	}

	uint8 Multiply(const uint8 X, const uint8 Y)
	{
		int32 Z = 0;
		for (int32 Bit = 7; Bit >= 0; --Bit)
		{
			Z = (Z << 1) ^ ((Z >> 7) * 0x11D);
			Z ^= ((Y >> Bit) & 1) * X;
		}
		return static_cast<uint8>(Z);
	}

	TArray<uint8> Divisor(const int32 Degree)
	{
		TArray<uint8> Result;
		Result.SetNumZeroed(Degree);
		Result[Degree - 1] = 1;
		uint8 Root = 1;
		for (int32 I = 0; I < Degree; ++I)
		{
			for (int32 J = 0; J < Degree; ++J)
			{
				Result[J] = Multiply(Result[J], Root);
				if (J + 1 < Degree)
				{
					Result[J] ^= Result[J + 1];
				}
			}
			Root = Multiply(Root, 0x02);
		}
		return Result;
	}

	TArray<uint8> Remainder(const TArray<uint8>& Data, const TArray<uint8>& By)
	{
		TArray<uint8> Result;
		Result.SetNumZeroed(By.Num());
		for (const uint8 Byte : Data)
		{
			const uint8 Factor = Byte ^ Result[0];
			Result.RemoveAt(0);
			Result.Add(0);
			for (int32 I = 0; I < Result.Num(); ++I)
			{
				Result[I] ^= Multiply(By[I], Factor);
			}
		}
		return Result;
	}

	struct FBuild
	{
		int32 Version = 1;
		int32 Size = 21;
		TArray<bool> Modules;
		TArray<bool> Function;

		void Set(const int32 X, const int32 Y, const bool bDark)
		{
			Modules[Y * Size + X] = bDark;
			Function[Y * Size + X] = true;
		}
		bool Get(const int32 X, const int32 Y) const { return Modules[Y * Size + X]; }

		TArray<int32> AlignmentPositions() const
		{
			TArray<int32> Result;
			if (Version == 1)
			{
				return Result;
			}
			const int32 Count = Version / 7 + 2;
			const int32 Step = FMath::DivideAndRoundUp(Version * 4 + 4, Count * 2 - 2) * 2;
			Result.Add(6);
			for (int32 I = 0, Pos = Size - 7; I < Count - 1; ++I, Pos -= Step)
			{
				Result.Insert(Pos, 1);
			}
			return Result;
		}

		void DrawFormat(const int32 Mask)
		{
			const int32 Data = FormatBitsM << 3 | Mask;
			int32 Rem = Data;
			for (int32 I = 0; I < 10; ++I)
			{
				Rem = (Rem << 1) ^ ((Rem >> 9) * 0x537);
			}
			const int32 Bits = (Data << 10 | Rem) ^ 0x5412;
			const auto Bit = [Bits](const int32 I) { return ((Bits >> I) & 1) != 0; };
			for (int32 I = 0; I <= 5; ++I) { Set(8, I, Bit(I)); }
			Set(8, 7, Bit(6));
			Set(8, 8, Bit(7));
			Set(7, 8, Bit(8));
			for (int32 I = 9; I < 15; ++I) { Set(14 - I, 8, Bit(I)); }
			for (int32 I = 0; I < 8; ++I) { Set(Size - 1 - I, 8, Bit(I)); }
			for (int32 I = 8; I < 15; ++I) { Set(8, Size - 15 + I, Bit(I)); }
			Set(8, Size - 8, true);
		}

		void DrawFunctionPatterns()
		{
			for (int32 I = 0; I < Size; ++I)
			{
				Set(6, I, I % 2 == 0);
				Set(I, 6, I % 2 == 0);
			}
			for (const FIntPoint& Finder : {FIntPoint(3, 3), FIntPoint(Size - 4, 3), FIntPoint(3, Size - 4)})
			{
				for (int32 DY = -4; DY <= 4; ++DY)
				{
					for (int32 DX = -4; DX <= 4; ++DX)
					{
						const int32 Dist = FMath::Max(FMath::Abs(DX), FMath::Abs(DY));
						const int32 X = Finder.X + DX, Y = Finder.Y + DY;
						if (X >= 0 && X < Size && Y >= 0 && Y < Size)
						{
							Set(X, Y, Dist != 2 && Dist != 4);
						}
					}
				}
			}
			const TArray<int32> Align = AlignmentPositions();
			const int32 Last = Align.Num() - 1;
			for (int32 I = 0; I < Align.Num(); ++I)
			{
				for (int32 J = 0; J < Align.Num(); ++J)
				{
					if ((I == 0 && J == 0) || (I == 0 && J == Last) || (I == Last && J == 0))
					{
						continue;
					}
					for (int32 DY = -2; DY <= 2; ++DY)
					{
						for (int32 DX = -2; DX <= 2; ++DX)
						{
							Set(Align[I] + DX, Align[J] + DY, FMath::Max(FMath::Abs(DX), FMath::Abs(DY)) != 1);
						}
					}
				}
			}
			DrawFormat(0);
			if (Version >= 7)
			{
				int32 Rem = Version;
				for (int32 I = 0; I < 12; ++I)
				{
					Rem = (Rem << 1) ^ ((Rem >> 11) * 0x1F25);
				}
				const int32 Bits = Version << 12 | Rem;
				for (int32 I = 0; I < 18; ++I)
				{
					const bool bDark = ((Bits >> I) & 1) != 0;
					const int32 A = Size - 11 + I % 3, B = I / 3;
					Set(A, B, bDark);
					Set(B, A, bDark);
				}
			}
		}

		void DrawCodewords(const TArray<uint8>& Data)
		{
			int32 I = 0;
			for (int32 Right = Size - 1; Right >= 1; Right -= 2)
			{
				if (Right == 6)
				{
					Right = 5;
				}
				for (int32 Vert = 0; Vert < Size; ++Vert)
				{
					for (int32 J = 0; J < 2; ++J)
					{
						const int32 X = Right - J;
						const bool bUpward = ((Right + 1) & 2) == 0;
						const int32 Y = bUpward ? Size - 1 - Vert : Vert;
						if (!Function[Y * Size + X] && I < Data.Num() * 8)
						{
							Modules[Y * Size + X] = ((Data[I >> 3] >> (7 - (I & 7))) & 1) != 0;
							++I;
						}
					}
				}
			}
		}

		void ApplyMask(const int32 Mask)
		{
			for (int32 Y = 0; Y < Size; ++Y)
			{
				for (int32 X = 0; X < Size; ++X)
				{
					bool bInvert = false;
					switch (Mask)
					{
					case 0: bInvert = (X + Y) % 2 == 0; break;
					case 1: bInvert = Y % 2 == 0; break;
					case 2: bInvert = X % 3 == 0; break;
					case 3: bInvert = (X + Y) % 3 == 0; break;
					case 4: bInvert = (X / 3 + Y / 2) % 2 == 0; break;
					case 5: bInvert = X * Y % 2 + X * Y % 3 == 0; break;
					case 6: bInvert = (X * Y % 2 + X * Y % 3) % 2 == 0; break;
					default: bInvert = ((X + Y) % 2 + X * Y % 3) % 2 == 0; break;
					}
					if (bInvert && !Function[Y * Size + X])
					{
						Modules[Y * Size + X] = !Modules[Y * Size + X];
					}
				}
			}
		}

		/** How badly it reads (runs of one colour, two-by-two blocks, imbalance; the finder-like rule left out). */
		int32 Penalty() const
		{
			int32 Result = 0;
			for (int32 Pass = 0; Pass < 2; ++Pass)
			{
				for (int32 A = 0; A < Size; ++A)
				{
					int32 Run = 1;
					for (int32 B = 1; B < Size; ++B)
					{
						const bool Here = Pass == 0 ? Get(B, A) : Get(A, B);
						const bool Before = Pass == 0 ? Get(B - 1, A) : Get(A, B - 1);
						if (Here == Before)
						{
							++Run;
							Result += Run == 5 ? 3 : Run > 5 ? 1 : 0;
						}
						else
						{
							Run = 1;
						}
					}
				}
			}
			int32 Dark = 0;
			for (int32 Y = 0; Y < Size; ++Y)
			{
				for (int32 X = 0; X < Size; ++X)
				{
					Dark += Get(X, Y) ? 1 : 0;
					if (X + 1 < Size && Y + 1 < Size)
					{
						const bool C = Get(X, Y);
						Result += C == Get(X + 1, Y) && C == Get(X, Y + 1) && C == Get(X + 1, Y + 1) ? 3 : 0;
					}
				}
			}
			const int32 Total = Size * Size;
			const int32 K = (FMath::Abs(Dark * 20 - Total * 10) + Total - 1) / Total - 1;
			return Result + FMath::Max(K, 0) * 10;
		}
	};
}

bool ChaosImpactQr::Encode(const FString& Text, FCode& Out)
{
	const FTCHARToUTF8 Utf8(*Text);
	const int32 Length = Utf8.Length();
	const uint8* Bytes = reinterpret_cast<const uint8*>(Utf8.Get());
	// The smallest version that holds it (byte mode: 4 bits of mode, the count, 8 bits a byte).
	int32 Version = 1;
	for (; Version <= 10; ++Version)
	{
		const int32 CountBits = Version <= 9 ? 8 : 16;
		if (4 + CountBits + Length * 8 <= DataCodewords(Version) * 8)
		{
			break;
		}
	}
	if (Version > 10)
	{
		return false;
	}
	const int32 Capacity = DataCodewords(Version) * 8;
	TArray<bool> Bits;
	const auto Append = [&Bits](const int32 Value, const int32 Count)
	{
		for (int32 I = Count - 1; I >= 0; --I)
		{
			Bits.Add(((Value >> I) & 1) != 0);
		}
	};
	Append(0x4, 4);
	Append(Length, Version <= 9 ? 8 : 16);
	for (int32 I = 0; I < Length; ++I)
	{
		Append(Bytes[I], 8);
	}
	Append(0, FMath::Min(4, Capacity - Bits.Num()));
	Append(0, (8 - Bits.Num() % 8) % 8);
	for (uint8 Pad = 0xEC; Bits.Num() < Capacity; Pad ^= 0xEC ^ 0x11)
	{
		Append(Pad, 8);
	}
	TArray<uint8> Data;
	Data.SetNumZeroed(Bits.Num() / 8);
	for (int32 I = 0; I < Bits.Num(); ++I)
	{
		Data[I >> 3] |= (Bits[I] ? 1 : 0) << (7 - (I & 7));
	}
	// Error correction, block by block, and the blocks interleaved.
	const int32 Blocks = BlocksM[Version];
	const int32 EccLen = EccPerBlockM[Version];
	const int32 RawCodewords = RawDataModules(Version) / 8;
	const int32 ShortBlocks = Blocks - RawCodewords % Blocks;
	const int32 ShortLen = RawCodewords / Blocks;
	const TArray<uint8> By = Divisor(EccLen);
	TArray<TArray<uint8>> Parts;
	for (int32 I = 0, K = 0; I < Blocks; ++I)
	{
		const int32 DataLen = ShortLen - EccLen + (I < ShortBlocks ? 0 : 1);
		TArray<uint8> Block(Data.GetData() + K, DataLen);
		K += DataLen;
		const TArray<uint8> Ecc = Remainder(Block, By);
		if (I < ShortBlocks)
		{
			Block.Add(0);
		}
		Block.Append(Ecc);
		Parts.Add(Block);
	}
	TArray<uint8> All;
	for (int32 I = 0; I < Parts[0].Num(); ++I)
	{
		for (int32 J = 0; J < Parts.Num(); ++J)
		{
			if (I != ShortLen - EccLen || J >= ShortBlocks)
			{
				All.Add(Parts[J][I]);
			}
		}
	}
	FBuild Build;
	Build.Version = Version;
	Build.Size = Version * 4 + 17;
	Build.Modules.SetNumZeroed(Build.Size * Build.Size);
	Build.Function.SetNumZeroed(Build.Size * Build.Size);
	Build.DrawFunctionPatterns();
	Build.DrawCodewords(All);
	// The mask that reads best.
	int32 BestMask = 0;
	int32 BestPenalty = TNumericLimits<int32>::Max();
	for (int32 Mask = 0; Mask < 8; ++Mask)
	{
		Build.ApplyMask(Mask);
		Build.DrawFormat(Mask);
		const int32 Penalty = Build.Penalty();
		if (Penalty < BestPenalty)
		{
			BestPenalty = Penalty;
			BestMask = Mask;
		}
		Build.ApplyMask(Mask);
	}
	Build.ApplyMask(BestMask);
	Build.DrawFormat(BestMask);
	Out.Size = Build.Size;
	Out.Modules = MoveTemp(Build.Modules);
	return true;
}
