// All icons, on a 20 x 20 grid with lines of the same width.
const paths = {
  devices: 'M2.5 4.5h10v7h-10zM5.5 14.5h4M7.5 11.5v3M15 7.5h2.5v8H13v-2',
  layout: 'M2.5 7.5h7v6h-7zM9.5 4.5h8v9h-8z',
  pairing: 'M8 12l4-4M9.5 6l1.5-1.5a3 3 0 0 1 4.5 4.5L14 10.5M10.5 14L9 15.5a3 3 0 0 1-4.5-4.5L6 9.5',
  settings: 'M3 6h7M14 6h3M3 14h3M10 14h7M12 4v4M8 12v4',
  minimize: 'M5 10h10',
  maximize: 'M5.5 5.5h9v9h-9z',
  restore: 'M5.5 7.5h7v7h-7zM7.5 7.5v-2h7v7h-2',
  close: 'M5.5 5.5l9 9M14.5 5.5l-9 9'
}

export function Icon({ name }: { name: keyof typeof paths }): React.JSX.Element {
  return (
    <svg
      width="20"
      height="20"
      viewBox="0 0 20 20"
      fill="none"
      stroke="currentColor"
      strokeWidth="1.5"
      strokeLinejoin="round"
      strokeLinecap="round"
      aria-hidden
    >
      <path d={paths[name]} />
    </svg>
  )
}
