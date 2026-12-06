let
  commit = "bc8a69ff7849332ba56a470809033a4beaa8279f";
  hash = "sha256:1narznrx9kji8g2dv795pb39gv5srqb60c01a72b5vw5q5jxy0an";
in
builtins.fetchTarball {
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  sha256 = hash;
}
