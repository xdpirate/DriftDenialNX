// Single place that includes libstratosphere.
//
// Atmosphere's own headers contain a few discarded [[nodiscard]] Result values
// (tipc_object_manager.hpp, ncm_install_task_data.hpp). They are upstream issues that
// show up in every translation unit that includes <stratosphere.hpp>, so they are
// silenced here, only while those headers are parsed. Our own code keeps full warnings.
#pragma once

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-result"
#include <stratosphere.hpp>
#pragma GCC diagnostic pop
