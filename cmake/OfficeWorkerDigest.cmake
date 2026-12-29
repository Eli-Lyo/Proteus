cmake_minimum_required(VERSION 3.25)
file(SHA256 "${WORKER}" digest)
file(WRITE "${OUTPUT}" "#pragma once\nnamespace engineer { inline constexpr auto officeWorkerSha256 = \"${digest}\"; }\n")
