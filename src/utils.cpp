#include "../include/utils.hpp"

#include <cstring>
#include <unistd.h>

AbsolutePathResolutionError::AbsolutePathResolutionError() : std::runtime_error("Failed to resolve the specified path to an absolute path.") {
  auto errno_as_msg = strerror(errno);
  this->reason = errno_as_msg;
}

// Note: This function also throws an exception if the path does not exist.
std::string to_absolute_path(std::string& path) {
  auto abs_path_ptr = realpath(
    path.c_str(),
    NULL
  );

  if (abs_path_ptr == NULL) {
    throw AbsolutePathResolutionError();
  }

  auto abs_path = std::string(abs_path_ptr);
  return abs_path;
}

int switch_to_original_user() {
  auto original_user_id = getuid();
  auto result = seteuid(original_user_id);
  return result;
}

int switch_to_root_user() {
  auto result = seteuid(ROOT_USER_ID);
  return result;
}

bool is_running_as_root_user() {
  auto current_user_id = geteuid();
  return current_user_id == ROOT_USER_ID;
}
