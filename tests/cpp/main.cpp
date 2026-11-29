// IAVis: IA Real-Time Visualization Library
//
// Copyright (C) 2026 I-A-S (ias@iasoft.dev)
// Copyright (C) 2026 IASoft (PVT) LTD (contact@iasoft.dev)
//
// This source code is licensed under the Apache License, Version 2.0.
// A copy of this license is included in the LICENSE file at the root of this project,
// and is also available at <https://www.apache.org/licenses/LICENSE-2.0>.

#include <auxid/macros.hpp>

import auxid;
import auxid.test;

using namespace au;

auto main(int argc, char *argv[]) -> int
{
  AU_UNUSED(argc);
  AU_UNUSED(argv);

  auxid::MainThreadGuard guard;

  detail::write_stdout(console::GREEN);
  detail::write_stdout("\n=============================\n");
  detail::write_stdout("   IAVis - Unit Test Suite\n");
  detail::write_stdout("=============================\n");
  detail::write_stdout(console::RESET);
  detail::write_stdout("\n");

  return test::TestRegistry::run_all();
}
