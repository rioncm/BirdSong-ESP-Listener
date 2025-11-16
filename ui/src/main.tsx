import { createRoot } from "react-dom/client";
import { HashRouter, Navigate, useRoutes } from "react-router-dom";
import IndexPage from "./pages/index.tsx";
import "./index.css";

const routes = [
    { path: "/", element: <IndexPage /> },
    { path: "*", element: <Navigate to="/" replace /> },
];

function App() {
    return useRoutes(routes);
}

createRoot(document.getElementById("root")!).render(
    <HashRouter>
        <App />
    </HashRouter>
);
