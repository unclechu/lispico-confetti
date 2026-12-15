rec {
  commit = "cf70c21f90b381f89422add6283e0cafb3b110ea";
  hash = "sha256:1nb1icami6f394jvlm53r2kq5z9rrfaj4sryfb5v23xdbn97m4cm";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
