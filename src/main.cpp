#include <string>
#include <stdlib.h>
#include <cerrno>
#include <sys/stat.h>
#include <vector>
#include <fstream>
#include <sstream>

#include "../include/CLI11.hpp"
#include "../libs/tiny-process-library/process.hpp"
#include "../include/utils.hpp"

bool does_folder_exist(std::string& folder_path) {
  struct stat info;
  auto stat_result = stat(
    folder_path.c_str(),
    &info
  );
  if (stat_result != 0) {
    return false;
  }
  auto does_path_refer_to_a_folder = info.st_mode & S_IFDIR;
  return does_path_refer_to_a_folder;
}

bool does_string_start_with(std::string& str, std::string& prefix) {
  if (str.compare(0, prefix.length(), prefix) == 0) {
    return true;
  }
  return false;
}

// Note: Due to the `std::variant` and `std::optional` types not being available in C++ 11 (since they were only introduced in C++ 17), exceptions are used to handle errors instead.
std::vector<std::string> get_mounted_folders_paths(std::string parent_folder_path) {
  auto parent_folder_abs_path = to_absolute_path(parent_folder_path);
  std::vector<std::string> mounted_folders_paths;
  std::stringstream findmnt_output_ss;
  auto on_findmnt_output = [&findmnt_output_ss](const char* bytes, size_t n) {
    findmnt_output_ss.write(bytes, n);
  };
  TinyProcessLib::Process findmnt_proc(
    "findmnt -o TARGET --raw --noheadings | sort -r",
    "",
    on_findmnt_output,
    on_findmnt_output
  );
  int findmnt_proc_exit_code = findmnt_proc.get_exit_status();
  if (findmnt_proc_exit_code != EXIT_SUCCESS) {
    throw std::runtime_error("An error occurred while executing the `findmnt` command.");
  }
  std::string current_findmnt_output_line;
  while (std::getline(findmnt_output_ss, current_findmnt_output_line)) {
    if (does_string_start_with(current_findmnt_output_line, parent_folder_abs_path) == true) {
      mounted_folders_paths.push_back(current_findmnt_output_line);
    }
  }

  // A fallback approach in case the `findmnt` command is not available.
  // auto mounts_file = std::ifstream("/proc/mounts");
  // if (mounts_file.is_open() == false) {
  //   throw std::runtime_error("Unable to read `/proc/mounts` file.");
  // }
  // while (true) {
  //   std::string line = "";
  //   auto getline_result = std::getline(mounts_file, line);
  //   if (static_cast<bool>(getline_result) == false) {
  //     break;
  //   }
  // }

  return mounted_folders_paths;
}

int main(int argc, char** argv) {
  CLI::App app {"This program recursively unmounts mounted folders starting from a specified folder, it requires root privileges to function as intended."};
  argv = app.ensure_utf8(argv);
  std::string start_folder_path = "";
  app.add_option("start-folder-path", start_folder_path, "The absolute/relative path to the folder to start recursively unmounting from.");
  bool try_lazy_unmount = false;
  app.add_flag("--try-lazy-unmount", try_lazy_unmount, "Specifies whether an attempt should be made to lazily unmount a mounted folder if it cannot be unmounted by other means.");
  bool try_force_unmount = false;
  app.add_flag("--try-force-unmount", try_force_unmount, "Specifies whether an attempt should be made to forcibly unmount a mounted folder if it cannot be unmounted by other means.");

  try {
    // Print the help message if no arguments were specified.
    if (argc == 1) {
      throw CLI::ParseError("[Error] No arguments were specified. Aborting...", 1);
    }

    app.parse(argc, argv);
  } catch (const CLI::ParseError& e) {
    return app.exit(e);
  }

  if (is_running_as_root_user() == false) {
    std::cerr << "This program must be run as root." << std::endl;
    return EXIT_FAILURE;
  }

  std::string start_folder_abs_path = "";
  try {
    start_folder_abs_path = to_absolute_path(start_folder_path);
  } catch (AbsolutePathResolutionError& e) {
    std::cerr << "[Error] Failed to get the absolute path of the specified start folder. Reason: " << e.reason << std::endl;
    return EXIT_FAILURE;
  }

  std::vector<std::string> mounted_folders_paths;
  try {
    mounted_folders_paths = get_mounted_folders_paths(start_folder_abs_path);
  } catch (std::runtime_error& e) {
    std::cerr << "[Error] Failed to retrieve paths to mounted folders in the specified folder. Reason: " << e.what() << std::endl;
    return EXIT_FAILURE;
  }

  bool did_an_unmnt_op_fail = false;
  switch_to_root_user();

  for (auto mounted_folder_path : mounted_folders_paths) {
    std::cout << "Unmounting `" << mounted_folder_path << "`..." << std::endl;
    auto umount_cmd_ss = std::stringstream();
    umount_cmd_ss << "sudo umount " << mounted_folder_path;
    auto umount_cmd = umount_cmd_ss.str();
    auto umount_cmd_exit_code = system(
      umount_cmd.c_str()
    );

    if (umount_cmd_exit_code == 0) {
      std::cout << "Done." << std::endl;
      continue;
    }

    std::cerr << "[Error] Failed to unmount `" << mounted_folder_path << "`." << std::endl;

    if (try_lazy_unmount == true) {
      std::cout << "Lazily unmounting `" << mounted_folder_path << "`..." << std::endl;
      auto lazy_umount_cmd_ss = std::stringstream();
      lazy_umount_cmd_ss << "sudo umount --lazy " << mounted_folder_path;
      auto lazy_umount_cmd = lazy_umount_cmd_ss.str();
      auto lazy_umount_cmd_exit_code = system(
        lazy_umount_cmd.c_str()
      );

      if (lazy_umount_cmd_exit_code == 0) {
        std::cout << "Done." << std::endl;
        continue;
      }

      std::cerr << "[Error] Failed to lazily unmount `" << mounted_folder_path << "`." << std::endl;
    }

    if (try_force_unmount == true) {
      std::cout << "Forcibly unmounting `" << mounted_folder_path << "`..." << std::endl;
      auto force_umount_cmd_ss = std::stringstream();
      force_umount_cmd_ss << "sudo umount --force " << mounted_folder_path;
      auto force_umount_cmd = force_umount_cmd_ss.str();
      auto force_umount_cmd_exit_code = system(
        force_umount_cmd.c_str()
      );

      if (force_umount_cmd_exit_code == 0) {
        std::cout << "Done." << std::endl;
        continue;
      }

      std::cerr << "[Error] Failed to forcibly unmount `" << mounted_folder_path << "`." << std::endl;
    }

    did_an_unmnt_op_fail = true;
  }

  if (did_an_unmnt_op_fail == true) {
    return EXIT_FAILURE;
  }

  return EXIT_SUCCESS;
}
