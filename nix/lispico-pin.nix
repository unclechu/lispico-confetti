rec {
  commit = "d99a06f209b9fa01eb631c3d58703e58ad6b4edc";
  hash = "sha256:1j835lrn63w3h765h4injj7pm68a4hzhzxw09ppppxl2l0l6xlly";
  url = "https://github.com/unclechu/lispico/archive/${commit}.tar.gz";
  pin = builtins.fetchTarball { inherit url; sha256 = hash; };
}
