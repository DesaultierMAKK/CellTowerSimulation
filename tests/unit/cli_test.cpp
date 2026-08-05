#include "cellsim/core/cli.hpp"

#include <gtest/gtest.h>

#include <sstream>
#include <string_view>
#include <vector>

#include "cellsim/core/version.hpp"

TEST(VersionTest, ReturnsProjectVersion) { EXPECT_EQ(cellsim::version(), "1.0.0"); }

TEST(CliTest, PrintsHelpWhenNoArgumentsAreProvided) {
  std::ostringstream output;
  std::ostringstream error;
  const std::vector<std::string_view> arguments;

  EXPECT_EQ(cellsim::run_cli(arguments, output, error), 0);
  EXPECT_NE(output.str().find("Usage:"), std::string::npos);
  EXPECT_TRUE(error.str().empty());
}

TEST(CliTest, PrintsVersion) {
  std::ostringstream output;
  std::ostringstream error;
  const std::vector<std::string_view> arguments{"--version"};

  EXPECT_EQ(cellsim::run_cli(arguments, output, error), 0);
  EXPECT_EQ(output.str(), "cell-sim 1.0.0\n");
  EXPECT_TRUE(error.str().empty());
}

TEST(CliTest, RejectsUnknownArgument) {
  std::ostringstream output;
  std::ostringstream error;
  const std::vector<std::string_view> arguments{"invalid"};

  EXPECT_EQ(cellsim::run_cli(arguments, output, error), 2);
  EXPECT_TRUE(output.str().empty());
  EXPECT_NE(error.str().find("Unknown argument"), std::string::npos);
}
