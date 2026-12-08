import { ReactNode } from "react";
import { useLocation } from "react-router-dom";
import { useInitializeWasm } from "../hooks/useInitializeWasm";
import { Footer } from "./Footer";
import { Header } from "./Header";

interface LayoutProps {
  children: ReactNode;
}

export function Layout({ children }: LayoutProps) {
  useInitializeWasm();
  const { pathname } = useLocation();
  if (pathname === "/call-zach") {
    return <main className="h-dvh flex flex-col">{children}</main>;
  }

  return (
    <div className="flex flex-col">
      <div className="min-h-dvh flex flex-col">
        <Header />
        <div className="flex-1 min-h-0 flex flex-col">{children}</div>
      </div>
      <Footer />
    </div>
  );
}
