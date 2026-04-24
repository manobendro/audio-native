{
    "targets": [
        {
            "target_name": "audio_native",
            "sources": [
                "src/addon.cc",
                "src/audio_engine.cc"
            ],
            "include_dirs": [
                "<!@(node -p \"require('node-addon-api').include\")",
                "deps"
            ],
            "defines": [
                "NAPI_CPP_EXCEPTIONS"
            ],
            "cflags_cc": ["-std=c++17", "-fexceptions"],
            "xcode_settings": {
                "GCC_ENABLE_CPP_EXCEPTIONS": "YES",
                "CLANG_CXX_LANGUAGE_STANDARD": "c++17",
                "MACOSX_DEPLOYMENT_TARGET": "10.13"
            },
            "msvs_settings": {
                "VCCLCompilerTool": {
                    "ExceptionHandling": 1,
                    "AdditionalOptions": ["/std:c++17"]
                }
            },
            "conditions": [
                [
                    "OS=='win'",
                    {
                        "sources": ["src/win_audio.cc"],
                        "libraries": ["-lole32"],
                        "defines": ["PLATFORM_WINDOWS"]
                    }
                ],
                [
                    "OS=='mac'",
                    {
                        "sources": ["src/mac_audio.mm"],
                        "link_settings": {
                            "libraries": [
                                "$(SDKROOT)/System/Library/Frameworks/CoreAudio.framework",
                                "$(SDKROOT)/System/Library/Frameworks/AudioToolbox.framework",
                                "$(SDKROOT)/System/Library/Frameworks/Foundation.framework",
                                "$(SDKROOT)/System/Library/Frameworks/AVFoundation.framework"
                            ]
                        },
                        "defines": ["PLATFORM_MACOS"],
                        "xcode_settings": {
                            "OTHER_CPLUSPLUSFLAGS": ["-ObjC++"]
                        }
                    }
                ],
                [
                    "OS=='linux'",
                    {
                        "sources": ["src/linux_audio.cc"],
                        "libraries": ["-lpulse", "-lasound"],
                        "defines": ["PLATFORM_LINUX"]
                    }
                ]
            ]
        }
    ]
}
