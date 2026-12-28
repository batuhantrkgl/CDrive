class Cdrive < Formula
  desc "Ultra-lightweight pure C99 Google Drive CLI"
  homepage "https://github.com/batuhantrkgl/CDrive"
  version "1.1.0"
  license "MIT"

  on_macos do
    if Hardware::CPU.arm?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.1.0/cdrive-darwin-arm64"
      sha256 "eac374cc42984c5c3f78a10ed88365a21cf39d3fe7a7e35d288c4b51d3446ea6"
    else
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.1.0/cdrive-darwin-x86_64"
      sha256 "eb0f2026634518010ce1ab212d91893fc2b92201021837f3aae572eaa741e07c"
    end
  end

  on_linux do
    if Hardware::CPU.arm? && Hardware::CPU.is_64_bit?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.1.0/cdrive-linux-arm64"
      sha256 "b8ebd2652b80ec7b4b532b36f7051b69c77009fb6ece5272d4fe9b9dc9e51876"
    elsif Hardware::CPU.intel? && Hardware::CPU.is_64_bit?
      url "https://github.com/batuhantrkgl/CDrive/releases/download/v1.1.0/cdrive-linux-x86_64"
      sha256 "605d50bacdb4e1ed6452c35f8967891a52eb51586fb6a5f51ee691e269a78b99"
    end
  end

  def install
    bin.install Dir["cdrive-*"].first => "cdrive"
  end

  test do
    assert_match "cdrive", shell_output("#{bin}/cdrive --no-color help")
  end
end
