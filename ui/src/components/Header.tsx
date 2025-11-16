import React from "react";

type NavView = "dashboard" | "settings";

type HeaderProps = {
  activeView: NavView;
  setupComplete: boolean;
  onNavigate: (view: NavView) => void;
};

const navItems: Array<{ id: NavView; label: string }> = [
  { id: "dashboard", label: "Dashboard" },
  { id: "settings", label: "Settings" },
];

const Header: React.FC<HeaderProps> = ({ activeView, setupComplete, onNavigate }) => {
  return (
    <header className="bg-gradient-to-r from-blue-600 via-green-500 to-orange-500 shadow-lg">
      <div className="mx-auto max-w-7xl px-4 sm:px-6 lg:px-8">
        <div className="flex h-16 items-center justify-between">
          <div className="flex items-center gap-3">
            <div className="relative flex aspect-square h-10 shrink-0 items-center justify-center overflow-hidden rounded bg-white shadow-md sm:h-14 md:h-16">
              <svg viewBox="0 0 290.8 205.3" className="block h-5/6 w-auto fill-black" preserveAspectRatio="xMidYMid meet" aria-hidden="true">
                <path d="M217.3,136l71.7,36.8c5.9,4.5-4,5.9-7.9,5.4-.2.2,2.6,3.8-.7,4.8-2.2.6-4,0-6.1-.6-10.7-3.4-27.6-14.7-38.9-20.1-8.6-4.1-19.6-9.9-28.6-12.4s-33.4-2.6-39.2-1.7c-5,.8-12.5,5.6-17.8,7.2s-14.9,2.5-15.6,2.9-2.3,5.1-3.8,6.7c-7.1,8.2-22.8,17.9-28.5,26.5-.8,1.2-1.3,2-.9,3.5,7.7,2.8,16.5-3.8,20,7-4.3-3.7-8-.7-12.5-.9-13.3-.5-26.9-1.8-39.9,2l-1.1-2.1-6.5,4c-.6-4.7,5.1-8.6,9-9.6,6-1.5,15.5,3.7,21-4.4-7.8.6-15.7.3-23.5,1s-5.5,1.8-7.2,1.8c-2.8,0-4.6-3.8-9.3,1.2,2.1-10.3,10.2-7.1,17.4-8.1s24.8-13.7,30.1-18.9,5.6-7,.8-9.9-14.5-4.5-20-7c-30.4-13.7-56.5-44.7-53.3-79.7.9-10.5,5.5-15.5,1.2-27.2-4.5-12.1-14.9-7.4-24.8-12.2-1.2-.6-2.7-.8-2.4-2.6.8-3.4,18.5-7.3,20.9-9.1s3.1-5.5,4.6-7.4c15.9-19.2,47.7-16.5,64.4.4s11.9,23.1,20,31c20.7,20.2,51.3,35.8,73,55,6.9,6.1,10.3,13.3,15.9,19.1s15.4,8.9,18.3,17.2ZM115.6,161.3l-30.6,24.5c0,2.2,12.7,2.1,14.5.6l20-18.1c1.5-1.7-2.3-7.3-4-6.9Z" />
              </svg>
            </div>
            <div>
              <span className="text-xl font-semibold text-white">BirdSong Listener</span>
              <span className="ml-3 inline-flex items-center rounded-full bg-white/20 px-2 py-0.5 text-xs font-semibold text-white">
                {setupComplete ? "Setup complete" : "Needs setup"}
              </span>
            </div>
          </div>
          <nav className="hidden space-x-6 md:flex">
            {navItems.map((item) => (
              <button
                key={item.id}
                type="button"
                className={`text-sm font-medium transition-colors ${
                  activeView === item.id ? "text-yellow-200" : "text-blue-100 hover:text-yellow-200"
                }`}
                aria-current={activeView === item.id ? "page" : undefined}
                onClick={() => onNavigate(item.id)}
              >
                {item.label}
              </button>
            ))}
          </nav>
          <div className="md:hidden">
            <label className="sr-only" htmlFor="nav-select">
              Navigation
            </label>
            <select
              id="nav-select"
              className="rounded-md bg-white/20 px-2 py-1 text-sm text-white"
              value={activeView}
              onChange={(event) => onNavigate(event.target.value as NavView)}
            >
              {navItems.map((item) => (
                <option key={item.id} value={item.id}>
                  {item.label}
                </option>
              ))}
            </select>
          </div>
        </div>
      </div>
    </header>
  );
};

export default Header;
