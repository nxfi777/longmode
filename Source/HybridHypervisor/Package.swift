// swift-tools-version: 6.0
import PackageDescription

let package = Package(
    name: "Engine",
    platforms: [.macOS(.v11)],
    products: [
        .library(name: "Engine", type: .static, targets: ["Engine"]),
        .executable(name: "engine-run", targets: ["engine-run"]),
    ],
    targets: [
        .target(name: "CEngine",
            cSettings: [
                .headerSearchPath("generated/zydis/include"),
                .headerSearchPath("generated/zydis/zycore/include"),
                .headerSearchPath("generated/zydis/src"),
                .define("ZYDIS_STATIC_BUILD"),
                .define("ZYCORE_STATIC_BUILD"),
                .define("ZYDIS_MINIMAL_MODE"),
                .define("ZYDIS_DISABLE_ENCODER"),
                .define("ZYDIS_DISABLE_FORMATTER"),
                .define("ZYDIS_DISABLE_AVX512"),
                .define("ZYDIS_DISABLE_KNC"),
                .define("ZYDIS_DISABLE_SEGMENT"),
                // Several vCPUs build blocks at once, each with its own state, which x28 points to: see tr_work.h.
                .define("TR_PER_THREAD"),
                .unsafeFlags([
                    "-march=armv8.5-a+crc", "-target", "arm64-apple-macosx11.0", "-ffixed-x28",
                    // How often each part of the translator ran for a recorded Windows (boot and program starts):
                    // the compiler lays the code out by it. What doesn't fit the source any more is left out.
                    "-fprofile-instr-use=" + Context.packageDirectory + "/translator.profdata",
                    "-mllvm", "-static-func-full-module-prefix=false",
                    "-Wno-profile-instr-out-of-date", "-Wno-profile-instr-unprofiled", "-Wno-backend-plugin",
                ]),
            ]
        ),
        .target(
            name: "Engine", dependencies: ["CEngine"],
            linkerSettings: [.linkedFramework("Hypervisor")]),
        .executableTarget(name: "engine-run", dependencies: ["Engine", "CEngine"]),
    ]
)
