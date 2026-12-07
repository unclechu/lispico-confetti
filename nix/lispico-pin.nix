rec {
  commit = "92dcf2ff6aa0d6e9077569aaeb020d7cf3953a93";
  hash = "sha256:05nx99q0zgj8bfla37gmrcgbzqsx2im32h24rqzrivmcql0j9ldk";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
