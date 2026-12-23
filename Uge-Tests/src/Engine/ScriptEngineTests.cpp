/**
 * @file ScriptEngineTests.cpp
 * @brief Tests for Uge::ScriptEngine without Mono.
 */

#include <ugpch.h>

#include "Uge/Scripting/ScriptEngine.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <limits>

namespace
{
	/** @brief The script engine as it starts from the repo root: no Mono, field storage only. */
	class ScriptEngineTest : public ::testing::Test
	{
	protected:
		void SetUp() override
		{
			if (std::filesystem::exists("mono/lib"))
			{
				GTEST_SKIP() << "Mono's runtime is in the working directory; run the tests from the repo root.";
			}
			Uge::ScriptEngine::Init();
		}

		void TearDown() override { Uge::ScriptEngine::Shutdown(); }
	};
}

TEST_F(ScriptEngineTest, LoadingAndUnloadingAProjectWorkWithoutMono)
{
	Uge::ScriptEngine::UnloadProject();
	Uge::ScriptEngine::LoadProject();
	Uge::ScriptEngine::UnloadProject();
}

TEST_F(ScriptEngineTest, UnloadingAProjectForgetsItsFieldValues)
{
	Uge::ScriptFieldMap* fields = Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(42));
	ASSERT_NE(fields, nullptr);

	Uge::ScriptFieldInstance& speed = (*fields)["Speed"];
	speed.Field.Name = "Speed";
	speed.Field.Type = Uge::ScriptFieldType::Float;
	speed.SetValue(2.5f);

	Uge::ScriptEngine::UnloadProject();

	fields = Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(42));
	ASSERT_NE(fields, nullptr);
	EXPECT_TRUE(fields->empty());
}

TEST_F(ScriptEngineTest, AnEntityWithoutAScriptObjectHasNoManagedInstance)
{
	EXPECT_EQ(Uge::ScriptEngine::GetManagedInstance(Uge::UUID(42)), nullptr);
	EXPECT_EQ(Uge::ScriptEngine::GetEntityScriptInstance(Uge::UUID(42)), nullptr);
}

TEST_F(ScriptEngineTest, RemovingAnEntitysFieldValuesLeavesTheOthers)
{
	(*Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(1)))["Speed"].SetValue(1.0f);
	(*Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(2)))["Speed"].SetValue(2.0f);

	Uge::ScriptEngine::RemoveScriptFieldMap(Uge::UUID(1));

	EXPECT_TRUE(Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(1))->empty());
	EXPECT_EQ(Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(2))->size(), 1u);
}

TEST(ScriptEngineWithoutInitTest, RemovingFieldValuesBeforeInitDoesNothing)
{
	Uge::ScriptEngine::RemoveScriptFieldMap(Uge::UUID(1));
	EXPECT_EQ(Uge::ScriptEngine::GetScriptFieldMap(Uge::UUID(1)), nullptr);
}

TEST(ScriptFieldInstanceTest, ASmallerValueClearsTheRestOfTheBuffer)
{
	Uge::ScriptFieldInstance field;
	field.SetValue(std::numeric_limits<uint64_t>::max());

	field.SetValue((uint8_t)1);

	EXPECT_EQ(field.GetValue<uint64_t>(), 1u);
}

TEST(ScriptFieldInstanceTest, HoldsAStringBesideTheBuffer)
{
	Uge::ScriptFieldInstance field;
	field.SetString("Hello");

	Uge::ScriptFieldInstance copy = field;

	EXPECT_EQ(copy.GetString(), "Hello");
	EXPECT_EQ(field.GetString(), "Hello");
}
