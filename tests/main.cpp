#include <cstdlib>
#include <limits.h>
#include <stdexcept>
#include <cstdio>
#include <array>

#define DOCTEST_CONFIG_IMPLEMENT
#include "include/doctest.h"
#include "../libs/tiny-process-library/process.hpp"
#include "../include/utils.hpp"

std::string get_current_program_path() {
  char current_program_path_buffer[PATH_MAX];
  ssize_t current_program_path_length = readlink(
    "/proc/self/exe",
    current_program_path_buffer,
    sizeof(current_program_path_buffer) - 1
  );

  if (current_program_path_length != -1) {
    current_program_path_buffer[current_program_path_length] = '\0';
    auto current_program_path = std::string(current_program_path_buffer);
    return current_program_path;
  }

  throw std::runtime_error("Unable to get the path of the currently executing program.");
}

std::string get_parent_path(std::string path) {
  size_t last_path_sep_char_index = path.find_last_of('/');

  if (last_path_sep_char_index == std::string::npos) {
    throw std::runtime_error("There is no parent path for the specified path.");
  }

  auto parent_path = path.substr(0, last_path_sep_char_index);
  return parent_path;
}

std::string get_current_program_folder_path() {
  auto current_program_path = get_current_program_path();
  auto current_program_folder_path = get_parent_path(current_program_path);
  return current_program_folder_path;
}

std::string get_launcher_path() {
  auto launcher_relative_path = get_current_program_folder_path() + std::string("/../../run");
  auto launcher_path = to_absolute_path(launcher_relative_path);
  return launcher_path;
}

auto launcher_path = get_launcher_path();

struct ProcessOutputResult {
  std::string output;
  int exit_code;
};

ProcessOutputResult exec(std::string command) {
  auto result = ProcessOutputResult();
  auto on_output = [&result](const char* bytes, size_t n) {
    auto bytes_as_str = std::string(bytes, n);
    result.output += bytes_as_str;
  };
  TinyProcessLib::Process process(command, "", on_output, on_output);
  result.exit_code = process.get_exit_status();
  return result;
}

ProcessOutputResult exec_program(std::vector<std::string> args, bool as_root) {
  auto cmd = launcher_path;
  if (as_root == true) {
    cmd = "sudo " + cmd;
  }
  for (auto arg : args) {
    cmd += " " + arg;
  }
  auto result = exec(cmd);
  return result;
}

TEST_CASE("No arguments are specified.") {
  auto result = exec_program({}, false);
  CHECK(
    result.output == "[Error] No arguments were specified. Aborting...\nRun with --help for more information.\n"
  );
  CHECK(result.exit_code == EXIT_FAILURE);
}

TEST_CASE("A non-existent folder is specified.") {
  auto result = exec_program(
    {
      "abc"
    },
    true
  );
  CHECK(
    result.output == "[Error] Failed to get the absolute path of the specified start folder. Reason: No such file or directory\n"
  );
  CHECK(result.exit_code == EXIT_FAILURE);
}

int bind_mount(std::string src_folder_path, std::string dest_folder_path) {
  auto result = exec("mount --bind " + src_folder_path + " " + dest_folder_path);
  return result.exit_code;
}

bool does_file_exist(std::string file_path) {
  auto file_exists = std::ifstream(file_path).good();
  return file_exists;
}

std::string create_temp_folder() {
  std::string temp_folder_path = "/tmp/rumount-test-XXXXXX";
  if (
    mkdtemp(
      const_cast<char*>(
        temp_folder_path.c_str()
      )
    ) == NULL
  ) {
    throw std::runtime_error("Failed to create temporary folder.");
  }
  return temp_folder_path;
}

class TempFolder {
public:
  std::string path;
  TempFolder(std::string folder_name) {
    this->path = "/tmp/" + folder_name + "-XXXXXX";
    if (
      mkdtemp(
        const_cast<char*>(
          this->path.c_str()
        )
      ) == NULL
    ) {
      throw std::runtime_error("Failed to create TempFolder.");
    }
  }
  void remove() {
    REQUIRE(
      exec("rm -rf " + this->path).exit_code == EXIT_SUCCESS
    );
  }
  ~TempFolder() {
  }
};

// This test case exists to verify that the program works for a specific use case of mine.
TEST_CASE("4 indirect child folders in a chroot folder have to be unmounted.") {
  TempFolder temp_folder("rumount-tc");
  std::array<std::array<std::string, 2>, 4> mounts {
    {
      {"src", "chroot/workspace/src"},
      {"include", "chroot/workspace/include"},
      {"bin", "chroot/workspace/bin"},
      {"my-void-packages", "chroot/mnt/my-void-packages"}
    }
  };
  for (auto mount : mounts) {
    for (auto path : mount) {
      REQUIRE(
        exec("mkdir -p " + temp_folder.path + "/" + path).exit_code == EXIT_SUCCESS
      );
    }
    auto mount_child_file_ofstream = std::ofstream(
      temp_folder.path + "/" + mount[0] + "/file.txt"
    );
    mount_child_file_ofstream << "A bunch of text.";
    REQUIRE(
      bind_mount(
        temp_folder.path + "/" + mount[0],
        temp_folder.path + "/" + mount[1]
      ) == EXIT_SUCCESS
    );
  }
  CHECK(
    exec_program(
      {temp_folder.path + "/chroot"},
      true
    ).exit_code == EXIT_SUCCESS
  );
  REQUIRE(
    exec("rm -rf " + temp_folder.path + "/chroot").exit_code == EXIT_SUCCESS
  );
  for (auto mount : mounts) {
    auto mount_child_file_path = temp_folder.path + "/" + mount[0] + "/file.txt";
    auto mount_child_file_ifstream = std::ifstream(mount_child_file_path);
    CHECK(
      mount_child_file_ifstream.good() == true
    );
    std::string mount_child_file_content;
    std::getline(mount_child_file_ifstream, mount_child_file_content, '\0');
    CHECK(
      mount_child_file_content == "A bunch of text."
    );
  }
  temp_folder.remove();
}

// Note: I'm not sure if this test case is needed.
TEST_CASE("2 direct child folders of the specified folder have to be unmounted.") {
  auto temp_folder = TempFolder("rumount-tc");
  std::array<std::string, 2> source_folder_names = {"folder-1", "folder-2"};
  for (auto source_folder_name : source_folder_names) {
    auto source_folder_path = temp_folder.path + "/" + source_folder_name;
    auto mirror_folder_path = source_folder_path + "-mirror";
    REQUIRE(
      exec("mkdir -p " + source_folder_path + " " + mirror_folder_path).exit_code == EXIT_SUCCESS
    );
  }
  std::string expected_file_text = "A bunch of text.";
  for (auto folder_name : source_folder_names) {
    auto file_path = temp_folder.path + "/" + folder_name + "/file.txt";
    std::ofstream file(file_path);
    file << expected_file_text;
    file.close();
    REQUIRE(
      bind_mount(
        temp_folder.path + "/" + folder_name,
        temp_folder.path + "/" + folder_name + "-mirror"
      ) == EXIT_SUCCESS
    );
  }
  CHECK(
    exec_program(
      {temp_folder.path},
      true
    ).exit_code == EXIT_SUCCESS
  );
  for (auto source_folder_name : source_folder_names) {
    auto folder_path = temp_folder.path + "/" + source_folder_name + "-mirror";
    REQUIRE(
      exec("rmdir " + folder_path).exit_code == EXIT_SUCCESS
    );
  }
  for (auto source_folder_name : source_folder_names) {
    auto file_path = temp_folder.path + "/" + source_folder_name + "/file.txt";
    std::ifstream file(file_path);
    CHECK(
      file.good() == true
    );
    std::stringstream file_content_stream;
    file_content_stream << file.rdbuf();
    auto file_content = file_content_stream.str();
    CHECK(file_content == expected_file_text);
  }
  temp_folder.remove();
}

int main(int argc, char** argv) {
  if (is_running_as_root_user() == false) {
    std::cerr << "This program must be run as root." << std::endl;
    return EXIT_FAILURE;
  }
  doctest::Context context;
  context.applyCommandLine(argc, argv);
  int status_code = context.run();
  return status_code;
}
