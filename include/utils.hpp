#include <string>
#include <stdexcept>

#define ROOT_USER_ID 0
#define SUDO(exec_block) \
  switch_to_root_user(); \
  exec_block \
  switch_to_original_user()

class AbsolutePathResolutionError : public std::runtime_error {
public:
  std::string reason = "";
  AbsolutePathResolutionError();
};
std::string to_absolute_path(std::string& path);
int switch_to_original_user();
int switch_to_root_user();
bool is_running_as_root_user();
