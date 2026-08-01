from conan import ConanFile
from conan.tools.cmake import CMakeDeps, CMakeToolchain
import os
import json

ROOT_PATH = os.getcwd()

class NormalClient(ConanFile):

    settings = "os", "arch", "build_type", "compiler"
    default_options = {
        "asio/*:use_boost": False,
        "opencv/*:shared": False,
        "opencv/*:with_v4l": False,
        "websocketpp/*:asio": "standalone",
    
    }

    def requirements(self):
        self.requires("opencv/4.12.0")
        self.requires("websocketpp/0.8.2")
        self.requires("nlohmann_json/3.11.3")

    def layout(self):
        self.folders.generators = os.path.join(
            ROOT_PATH, "build", "dep",
            f"{str(self.settings.build_type)}_{str(self.settings.arch)}"
        )

    def config_options(self):
        if self.settings.os == "Linux":
            self.options["opencv"].with_v4l = True

    def generate(self):
        cm = CMakeDeps(self)
        cm.generate()

        tc = CMakeToolchain(self)
        if self.settings.os == "Linux":
            tc.generator = "Unix Makefiles"
        elif self.settings.os == "Windows":
            tc.generator = "Visual Studio 17 2022"
        else:
            tc.generator = "Ninja"
        tc.generate()

        conan_preset_file = os.path.join(self.folders.generators, "CMakePresets.json")
        with open(conan_preset_file, "r") as preset_file:
            presets = json.load(preset_file)
            presets["configurePresets"] = []
            presets["buildPresets"] = []
            presets["testPresets"] = []
        with open(conan_preset_file, "w") as preset_file:
            json.dump(presets, preset_file, indent=2)