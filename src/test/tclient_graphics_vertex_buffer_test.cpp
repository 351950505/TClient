#include <engine/client/graphics_threaded_vertex_buffer.h>

#include <gtest/gtest.h>

#include <cstddef>
#include <vector>

namespace
{
	constexpr int MAX_TEST_VERTICES = 32 * 1024;

	struct CVertexBatchHarness
	{
		std::vector<int> m_aVertices = std::vector<int>(MAX_TEST_VERTICES, -1);
		std::vector<int> m_vRendered;
		int m_NumVertices = 0;
		int m_NextPrimitive = 0;
		bool m_OutOfRangeWrite = false;
		bool m_FlushOutOfRange = false;
		int m_FlushCount = 0;

		void Flush()
		{
			if(m_NumVertices > MAX_TEST_VERTICES)
				m_FlushOutOfRange = true;
			const int SafeCount = std::min(m_NumVertices, MAX_TEST_VERTICES);
			for(int i = 0; i < SafeCount; ++i)
				m_vRendered.push_back(m_aVertices[i]);
			m_NumVertices = 0;
			++m_FlushCount;
		}

		void Append(size_t NumPrimitives, int VerticesPerPrimitive)
		{
			const int FirstPrimitive = m_NextPrimitive;
			const bool Valid = graphics_threaded::ForEachVertexBatch(
				m_NumVertices, NumPrimitives, VerticesPerPrimitive, MAX_TEST_VERTICES,
				[this] { Flush(); },
				[this, VerticesPerPrimitive, FirstPrimitive](int VertexOffset, size_t PrimitiveOffset, size_t PrimitiveCount) {
					for(size_t i = 0; i < PrimitiveCount; ++i)
					{
						const int PrimitiveId = FirstPrimitive + (int)(PrimitiveOffset + i);
						for(int n = 0; n < VerticesPerPrimitive; ++n)
						{
							const int Index = VertexOffset + (int)i * VerticesPerPrimitive + n;
							if(Index < 0 || Index >= MAX_TEST_VERTICES)
							{
								m_OutOfRangeWrite = true;
								continue;
							}
							m_aVertices[Index] = PrimitiveId;
						}
					}
				},
				[this](int Count) {
					m_NumVertices += Count;
					if(m_NumVertices >= MAX_TEST_VERTICES)
						Flush();
				});
			EXPECT_TRUE(Valid);
			m_NextPrimitive += (int)NumPrimitives;
		}
	};

	std::vector<int> ExpectedPrimitives(int NumPrimitives, int VerticesPerPrimitive)
	{
		std::vector<int> Expected;
		for(int Primitive = 0; Primitive < NumPrimitives; ++Primitive)
			for(int Vertex = 0; Vertex < VerticesPerPrimitive; ++Vertex)
				Expected.push_back(Primitive);
		return Expected;
	}

	void ExpectRenderedTail(const CVertexBatchHarness &Harness, const std::vector<int> &Expected)
	{
		ASSERT_GE(Harness.m_vRendered.size(), Expected.size());
		const std::vector<int> Actual(Harness.m_vRendered.end() - Expected.size(), Harness.m_vRendered.end());
		EXPECT_EQ(Actual, Expected);
	}
}

TEST(GraphicsVertexBuffer, FlushesBeforeFourVertexBatchWouldCrossCapacity)
{
	CVertexBatchHarness Harness;
	Harness.m_NumVertices = MAX_TEST_VERTICES - 16;
	Harness.Append(1, 4);
	Harness.Append(4, 4);
	Harness.Flush();

	EXPECT_FALSE(Harness.m_OutOfRangeWrite);
	EXPECT_FALSE(Harness.m_FlushOutOfRange);
	ExpectRenderedTail(Harness, ExpectedPrimitives(5, 4));
}

TEST(GraphicsVertexBuffer, FlushesBeforeSixVertexBatchWouldCrossCapacity)
{
	CVertexBatchHarness Harness;
	Harness.m_NumVertices = MAX_TEST_VERTICES - 8;
	Harness.Append(2, 6);
	Harness.Flush();

	EXPECT_FALSE(Harness.m_OutOfRangeWrite);
	EXPECT_FALSE(Harness.m_FlushOutOfRange);
	ExpectRenderedTail(Harness, ExpectedPrimitives(2, 6));
}

TEST(GraphicsVertexBuffer, SplitsPrimitiveBatchLargerThanCapacity)
{
	CVertexBatchHarness Harness;
	constexpr int NUM_QUADS = MAX_TEST_VERTICES / 4 + 3;
	Harness.Append(NUM_QUADS, 4);
	Harness.Flush();

	EXPECT_FALSE(Harness.m_OutOfRangeWrite);
	EXPECT_FALSE(Harness.m_FlushOutOfRange);
	ExpectRenderedTail(Harness, ExpectedPrimitives(NUM_QUADS, 4));
}
