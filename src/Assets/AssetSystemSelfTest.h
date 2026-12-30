#pragma once

namespace Binax {

// Headless pipeline check: project/meta round-trip, GUID references,
// dependencies, cache reuse/corruption, asynchronous loads, resource sharing,
// reimport with settings changes and hot reload with structured errors.
bool RunAssetSystemSelfTest();

} // namespace Binax
