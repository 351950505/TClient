#include "test.h"

#include <engine/shared/datafile.h>
#include <engine/shared/map.h>
#include <engine/storage.h>

#include <game/collision.h>
#include <game/gamecore.h>
#include <game/layers.h>
#include <game/mapitems.h>

#include <gtest/gtest.h>

#include <array>
#include <memory>
#include <type_traits>

static_assert(!std::is_copy_constructible_v<CCollision::CScopedDoorTiles>);
static_assert(!std::is_move_constructible_v<CCollision::CScopedDoorTiles>);

class TClientFastPracticeCollision : public ::testing::Test
{
protected:
	CTestInfo m_Info;
	std::unique_ptr<IStorage> m_pStorage;
	CMap m_Map;
	CLayers m_Layers;
	CCollision m_Collision;

	void SetUp() override
	{
		m_Info.m_DeleteTestStorageFilesOnSuccess = true;
		m_pStorage = m_Info.CreateTestStorage();
		ASSERT_NE(m_pStorage, nullptr);

		CDataFileWriter Writer;
		ASSERT_TRUE(Writer.Open(m_pStorage.get(), "practice-doors.map"));
		CMapItemVersion Version = {1};
		Writer.AddItem(MAPITEMTYPE_VERSION, 0, sizeof(Version), &Version);
		CMapItemGroup Group = {};
		Group.m_Version = 3;
		Group.m_ParallaxX = Group.m_ParallaxY = 100;
		Group.m_NumLayers = 2;
		StrToInts(Group.m_aName, std::size(Group.m_aName), "Game");
		Writer.AddItem(MAPITEMTYPE_GROUP, 0, sizeof(Group), &Group);

		CTile aTiles[4] = {};
		CMapItemLayerTilemap Game = {};
		Game.m_Layer.m_Type = LAYERTYPE_TILES;
		Game.m_Version = 3;
		Game.m_Width = Game.m_Height = 2;
		Game.m_Flags = TILESLAYERFLAG_GAME;
		Game.m_Color = {255, 255, 255, 255};
		Game.m_ColorEnv = Game.m_Image = -1;
		Game.m_Tele = Game.m_Speedup = Game.m_Front = Game.m_Switch = Game.m_Tune = -1;
		Game.m_Data = Writer.AddData(sizeof(aTiles), aTiles);
		StrToInts(Game.m_aName, std::size(Game.m_aName), "Game");
		Writer.AddItem(MAPITEMTYPE_LAYER, 0, sizeof(Game), &Game);

		CSwitchTile aSwitchTiles[4] = {};
		CMapItemLayerTilemap Switch = Game;
		Switch.m_Flags = TILESLAYERFLAG_SWITCH;
		Switch.m_Switch = Writer.AddData(sizeof(aSwitchTiles), aSwitchTiles);
		StrToInts(Switch.m_aName, std::size(Switch.m_aName), "Switch");
		Writer.AddItem(MAPITEMTYPE_LAYER, 1, sizeof(Switch), &Switch);
		Writer.Finish();

		ASSERT_TRUE(m_Map.Load(m_pStorage.get(), "practice-doors.map", IStorage::TYPE_ALL));
		m_Layers.Init(&m_Map, false, false);
		ASSERT_NE(m_Layers.SwitchLayer(), nullptr);
		m_Collision.Init(&m_Layers);
		ASSERT_EQ(m_Collision.GetWidth(), 2);
		ASSERT_EQ(m_Collision.GetHeight(), 2);
	}

	CDoorTile Door(int Index = 0) const
	{
		CDoorTile Result{};
		m_Collision.GetDoorTile(Index, &Result);
		return Result;
	}
};

TEST_F(TClientFastPracticeCollision, PracticeWritesDoNotChangeServerDoors)
{
	m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 3);
	std::array<CDoorTile, 4> Practice{};
	{
		CCollision::CScopedDoorTiles Scope(&m_Collision, Practice.data());
		EXPECT_EQ(Door().m_Index, 0);
		m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOP, TILEFLAG_ROTATE, 7);
		EXPECT_EQ(Door().m_Index, TILE_STOP);
		EXPECT_EQ(Door().m_Number, 7);
		EXPECT_EQ(Practice[0].m_Flags, TILEFLAG_ROTATE);
	}
	EXPECT_EQ(Door().m_Index, TILE_STOPA);
	EXPECT_EQ(Door().m_Number, 3);
	EXPECT_EQ(Practice[0].m_Number, 7);
	m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 9);
	EXPECT_EQ(Practice[0].m_Number, 7);
}

TEST_F(TClientFastPracticeCollision, TileExistenceUsesOnlyTheScopedGrid)
{
	std::array<CDoorTile, 4> Practice{};
	EXPECT_FALSE(m_Collision.TileExists(0));
	{
		CCollision::CScopedDoorTiles Scope(&m_Collision, Practice.data());
		m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 2);
		EXPECT_TRUE(m_Collision.TileExists(0));
	}
	EXPECT_FALSE(m_Collision.TileExists(0));
	EXPECT_EQ(Door().m_Index, 0);
}

TEST_F(TClientFastPracticeCollision, NestedScopesRestoreTheirImmediateParent)
{
	m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 1);
	std::array<CDoorTile, 4> Outer{}, Inner{};
	{
		CCollision::CScopedDoorTiles Scope(&m_Collision, Outer.data());
		m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 2);
		{
			CCollision::CScopedDoorTiles Nested(&m_Collision, Inner.data());
			m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 3);
			EXPECT_EQ(Door().m_Number, 3);
		}
		EXPECT_EQ(Door().m_Number, 2);
	}
	EXPECT_EQ(Door().m_Number, 1);
	EXPECT_EQ(Outer[0].m_Number, 2);
	EXPECT_EQ(Inner[0].m_Number, 3);
}

TEST_F(TClientFastPracticeCollision, EarlyReturnAndRepeatedScopesDoNotLeavePointers)
{
	m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 5);
	const auto QueryPractice = [&]() {
		std::array<CDoorTile, 4> Temporary{};
		CCollision::CScopedDoorTiles Scope(&m_Collision, Temporary.data());
		m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 8);
		return Door().m_Number;
	};
	for(int i = 0; i < 32; ++i)
	{
		EXPECT_EQ(QueryPractice(), 8);
		EXPECT_EQ(Door().m_Number, 5);
	}
}

TEST_F(TClientFastPracticeCollision, NullArgumentsDoNotChangeTheCurrentGrid)
{
	m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 4);
	std::array<CDoorTile, 4> Unused{};
	{
		CCollision::CScopedDoorTiles NoGrid(&m_Collision, nullptr);
		CCollision::CScopedDoorTiles NoCollision(nullptr, Unused.data());
		EXPECT_EQ(Door().m_Number, 4);
		m_Collision.SetDoorCollisionAt(16.0f, 16.0f, TILE_STOPA, 0, 6);
	}
	EXPECT_EQ(Door().m_Number, 6);
	EXPECT_EQ(Unused[0].m_Index, 0);
}

TEST(TClientFastPracticeCollisionScope, RestoresAnInitiallyAbsentDoorGrid)
{
	CCollision Collision;
	CDoorTile Tile{};
	{
		std::array<CDoorTile, 1> Practice{};
		Practice[0].m_Index = TILE_STOPA;
		Practice[0].m_Number = 7;
		CCollision::CScopedDoorTiles Scope(&Collision, Practice.data());
		Collision.GetDoorTile(0, &Tile);
		EXPECT_EQ(Tile.m_Number, 7);
	}
	Collision.GetDoorTile(0, &Tile);
	EXPECT_EQ(Tile.m_Index, 0);
	EXPECT_EQ(Tile.m_Number, 0);
}
