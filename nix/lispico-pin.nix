rec {
  commit = "d71bfcdd824e6a93e6f1b8974af8b966e89a1d47";
  hash = "sha256:1qjckf8qbnwky1wl9iav0c85ziymhxfwly2ka42j3y7jan4mfw6p";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
