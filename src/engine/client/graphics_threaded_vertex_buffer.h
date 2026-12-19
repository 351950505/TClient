#ifndef ENGINE_CLIENT_GRAPHICS_THREADED_VERTEX_BUFFER_H
#define ENGINE_CLIENT_GRAPHICS_THREADED_VERTEX_BUFFER_H

#include <algorithm>
#include <cstddef>

namespace graphics_threaded
{
	template<typename TFlush, typename TWrite, typename TAdd>
	bool ForEachVertexBatch(int &NumVertices, size_t NumPrimitives, int VerticesPerPrimitive, int VertexCapacity, TFlush &&Flush, TWrite &&Write, TAdd &&Add)
	{
		if(VerticesPerPrimitive <= 0 || VertexCapacity < VerticesPerPrimitive || NumVertices < 0 || NumVertices > VertexCapacity)
			return false;

		size_t PrimitiveOffset = 0;
		while(PrimitiveOffset < NumPrimitives)
		{
			const int PrimitivesAvailable = (VertexCapacity - NumVertices) / VerticesPerPrimitive;
			if(PrimitivesAvailable == 0)
			{
				Flush();
				if(NumVertices != 0)
					return false;
				continue;
			}

			const size_t BatchCount = std::min(NumPrimitives - PrimitiveOffset, (size_t)PrimitivesAvailable);
			const int BatchVertices = (int)(BatchCount * VerticesPerPrimitive);
			Write(NumVertices, PrimitiveOffset, BatchCount);
			Add(BatchVertices);
			PrimitiveOffset += BatchCount;

			if(NumVertices < 0 || NumVertices > VertexCapacity)
				return false;
		}
		return true;
	}
}

#endif
